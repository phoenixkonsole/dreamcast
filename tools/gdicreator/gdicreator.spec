# pyinstaller tools/gdicreator/gdicreator.spec - (c) 2026 Pascal Papara, GPL v3
import os
import sys
import wasmtime

here = SPECPATH
d3dc = os.path.join(here, "..", "d3dc")
sedc = os.path.join(here, "..", "sedc")
rtcw = os.path.join(here, "..", "..", "rtcw", "tools")
et = os.path.join(here, "..", "..", "et", "tools")
quake2 = os.path.join(here, "..", "..", "quake2", "tools")
renegade = os.path.join(here, "..", "..", "renegade", "tools")
mohaa = os.path.join(here, "..", "..", "mohaa", "tools")
jediknight = os.path.join(here, "..", "..", "jediknight", "tools")
redline = os.path.join(here, "..", "..", "redline", "tools")
sodium = os.path.join(here, "..", "..", "sodium", "tools")
racer = os.path.join(here, "..", "..", "racer", "tools")
speeddreams = os.path.join(here, "..", "..", "speeddreams", "tools")
avp = os.path.join(here, "..", "..", "avp", "tools")
crazytaxi3 = os.path.join(here, "..", "..", "crazytaxi3", "tools")
sonicheroes = os.path.join(here, "..", "..", "sonicheroes", "tools")
purereality = [os.path.join(here, "..", "..", "purereality", p) for p in ("convert", "scan", "vm", "demo")]
racekit = os.path.join(here, "..", "..", "racekit", "tools")
torcs = os.path.join(here, "..", "..", "torcs", "tools")
sys.path[:0] = [d3dc, sedc, rtcw, et, quake2, renegade, mohaa, jediknight, redline, sodium, racer, speeddreams, torcs, avp, crazytaxi3, sonicheroes, racekit]
sys.path += purereality
hidden = []
# wasmtime loads its library from a folder named after the system
root = os.path.dirname(wasmtime.__file__)
binaries = [(os.path.join(r, f), os.path.join("wasmtime", os.path.relpath(r, root)))
            for r, _, fs in os.walk(root) for f in fs if f.endswith((".so", ".dll", ".dylib"))]
assert binaries, "no wasmtime library"
datas = []
datas += [(os.path.join(here, "resources", f), "resources")
          for f in ("1ST_READ.BIN", "IP.BIN", "pvrtex.wasm", "doomscript.wasm", "adpcm.wasm", "neotiles.wasm")]
datas += [(os.path.join(here, "resources", "tdm", f), os.path.join("resources", "tdm"))
          for f in ("1ST_READ.BIN", "IP.BIN", "doomscript.wasm")]
datas += [(os.path.join(here, "resources", "browser", f), os.path.join("resources", "browser"))
          for f in os.listdir(os.path.join(here, "resources", "browser"))]
datas += [(os.path.join(here, "resources", "qrx", f), os.path.join("resources", "qrx"))
          for f in ("1ST_READ.BIN", "IP.BIN", "sys.zip")]
datas += [(os.path.join(here, "resources", "descent3", f), os.path.join("resources", "descent3"))
          for f in ("1ST_READ.BIN", "IP.BIN", "anarchy.ovl", "lan.ovl")]
hidden += ["creator.descent3"]
datas += [(os.path.join(here, "resources", "sam", f), os.path.join("resources", "sam"))
          for f in ("1ST_READ.BIN", "IP.BIN", "SAM.EH", "DEMO-LICENCE.txt")]
datas += [(os.path.join(here, "resources", "rtcw", f), os.path.join("resources", "rtcw")) for f in ("1ST_READ.BIN", "IP.BIN")]
datas += [(os.path.join(here, "resources", "et", f), os.path.join("resources", "et")) for f in ("1ST_READ.BIN", "IP.BIN")]
hidden += ["creator.et", "etdata.convert", "etdata.level", "etdata.simpler"]
datas += [(os.path.join(here, "resources", game, f), os.path.join("resources", game)) for game in ("quake2", "kingpin") for f in ("1ST_READ.BIN", "IP.BIN", "pc.zip")]
datas += [(os.path.join(here, "resources", "quake2", "online.txt"), os.path.join("resources", "quake2"))]
hidden += ["creator.quake2", "creator.kingpin", "q2data"]
hidden += ["q2data." + f[:-3] for f in os.listdir(os.path.join(quake2, "q2data")) if f.endswith(".py") and f != "__init__.py"]
datas += [(os.path.join(here, "resources", "avp", f), os.path.join("resources", "avp")) for f in ("MARINE.BIN", "ALIEN.BIN", "PREDATOR.BIN", "IP.BIN", "LICENCE.TXT")]
hidden += ["creator.avp", "avpdata", "avpdata.convert"]
datas += [(os.path.join(here, "resources", "crazytaxi3", f), os.path.join("resources", "crazytaxi3")) for f in ("1ST_READ.BIN", "IP.BIN", "NOTICE.TXT", "HINWEIS.TXT")]
hidden += ["creator.crazytaxi3", "ctdata", "rk", "rk.tex", "rk.mesh"]
hidden += ["ctdata." + f[:-3] for f in os.listdir(os.path.join(crazytaxi3, "ctdata")) if f.endswith(".py") and f != "__init__.py"]
datas += [(os.path.join(here, "resources", "purereality", f), os.path.join("resources", "purereality")) for f in ("1ST_READ.BIN", "IP.BIN", "NOTICE.TXT", "HINWEIS.TXT", "TAG.PRM", "NACHT.PRM", "KAMPF.PRM")]
datas += [(os.path.join(purereality[3], "alltag.prl"), ".")]
datas += [(os.path.join(here, "resources", "sonicheroes", f), os.path.join("resources", "sonicheroes")) for f in ("1ST_READ.BIN", "IP.BIN", "NOTICE.TXT", "HINWEIS.TXT")]
hidden += ["creator.sonicheroes", "shdata"]
hidden += ["shdata." + f[:-3] for f in os.listdir(os.path.join(sonicheroes, "shdata")) if f.endswith(".py") and f != "__init__.py"]
hidden += ["creator.purereality", "choose", "scene", "baked", "relief", "share", "shrink", "photo", "flat", "assets", "pak", "package", "kismet", "ue4scan", "alltag",
           "assembler", "blueprint", "bundle", "logic", "machine", "natives", "values", "world"]
hidden += ["creator.rtcw", "rtcwdata.convert", "rtcwdata.order", "rtcwdata.split", "rtcwdata.unwise"]
datas += [(os.path.join(here, "resources", "renegade", f), os.path.join("resources", "renegade")) for f in ("1ST_READ.BIN", "IP.BIN")]
hidden += ["creator.renegade", "rendata"]
hidden += ["rendata." + f[:-3] for f in os.listdir(os.path.join(renegade, "rendata")) if f.endswith(".py") and f != "__init__.py"]
datas += [(os.path.join(here, "resources", "mohaa", f), os.path.join("resources", "mohaa")) for f in ("1ST_READ.BIN", "IP.BIN")]
datas += [(os.path.join(here, "resources", "spearhead", "IP.BIN"), os.path.join("resources", "spearhead"))]
datas += [(os.path.join(mohaa, "mohdata", f + ".txt"), "mohdata") for f in ("m3l3", "mp_malta_dm", "mp_druckkammern_tow")]
datas += [(os.path.join(mohaa, "mohdata", f + ".looks"), "mohdata") for f in ("mp_malta_dm", "mp_druckkammern_tow")]
hidden += ["creator.mohaa", "creator.spearhead", "mohdata"]
hidden += ["mohdata." + f[:-3] for f in os.listdir(os.path.join(mohaa, "mohdata")) if f.endswith(".py") and f != "__init__.py"]
for key in ("jk2", "ja"):
    datas += [(os.path.join(here, "resources", key, f), os.path.join("resources", key)) for f in ("1ST_READ.BIN", "IP.BIN")]
hidden += ["creator.jedi", "creator.jk2", "creator.ja", "jkdata"]
hidden += ["jkdata." + f[:-3] for f in os.listdir(os.path.join(jediknight, "jkdata")) if f.endswith(".py") and f != "__init__.py"]
for key in ("cd32", "cromag", "dullsville", "jaguar", "megadrive", "neogeo", "nintendont", "pcecd", "playstation", "redline", "saturn", "sodium", "spaltzeit", "stuntrally", "threedo", "torcs"):         # free games of our own
    if os.path.isfile(os.path.join(here, "creator", key + ".py")):
        folder = os.path.join(here, "resources", key)
        datas += [(os.path.join(r, f), os.path.join("resources", key, os.path.relpath(r, folder))) for r, _, fs in os.walk(folder) for f in fs]
        hidden += ["creator." + key]
hidden += ["rdata"] + ["rdata." + f[:-3] for f in os.listdir(os.path.join(redline, "rdata")) if f.endswith(".py") and f != "__init__.py"]
hidden += ["sdata"] + ["sdata." + f[:-3] for f in os.listdir(os.path.join(sodium, "sdata")) if f.endswith(".py") and f != "__init__.py"]
datas += [(os.path.join(here, "resources", "racer", f), os.path.join("resources", "racer")) for f in ("1ST_READ.BIN", "IP.BIN", "LICENSE")]
hidden += ["creator.racer", "racerdata"]
datas += [(os.path.join(here, "resources", "speeddreams", f), os.path.join("resources", "speeddreams")) for f in ("1ST_READ.BIN", "IP.BIN", "LICENCE.TXT")]
datas += [(os.path.join(speeddreams, "sddata", f), "sddata") for f in ("maps.txt", "letters.bin", "forms.bin")]
hidden += ["creator.speeddreams", "sddata", "sddata.convert", "sddata.forms", "tdata"]
hidden += ["tdata." + f[:-3] for f in os.listdir(os.path.join(torcs, "tdata")) if f.endswith(".py") and f != "__init__.py"]
hidden += ["racerdata." + f[:-3] for f in os.listdir(os.path.join(racer, "racerdata")) if f.endswith(".py") and f != "__init__.py"]
datas += [(os.path.join(here, "resources", "shots", f), os.path.join("resources", "shots"))
          for f in os.listdir(os.path.join(here, "resources", "shots"))]
hidden += ["creator.catalog", "creator.widgets"]
datas += [(os.path.join(sedc, "sedc", f), "sedc") for f in ("classes.json", "start.txt")]
hidden += ["sedc." + f[:-3] for f in os.listdir(os.path.join(sedc, "sedc")) if f.endswith(".py") and f != "__init__.py"]
hidden += ["miniaudio", "_miniaudio", "_cffi_backend", "creator.games", "creator.sam"]
hidden += ["convert", "creator.selftest", "creator.gui", "creator.demo", "creator.browser", "creator.qrx", "creator.lha", "certifi"]
hidden += ["d3dc." + f[:-3] for f in os.listdir(os.path.join(d3dc, "d3dc")) if f.endswith(".py") and f != "__init__.py"]
a = Analysis([os.path.join(here, "gdicreator.py")], pathex=[here, d3dc, sedc, rtcw, et, quake2, renegade, mohaa, jediknight, redline, sodium, racer, speeddreams, torcs, avp, crazytaxi3, sonicheroes, racekit, *purereality], datas=datas, binaries=binaries,
             hiddenimports=hidden)
pyz = PYZ(a.pure)
mac = sys.platform == "darwin"
exe = EXE(pyz, a.scripts, exclude_binaries=True, name="Doom3DC-Creator", console=not mac,
          hide_console="hide-early" if sys.platform == "win32" else None)
coll = COLLECT(exe, a.binaries, a.datas, name="Doom3DC-Creator")
if mac:
    app = BUNDLE(coll, name="Doom3DC-Creator.app", bundle_identifier="org.doom3dc.creator",
                 info_plist={"NSHumanReadableCopyright": "© 2026 Pascal Papara"})
