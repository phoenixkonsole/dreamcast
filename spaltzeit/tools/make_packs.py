#!/usr/bin/env python3
"""Packt die Daten je Kapitel in eine Datei, damit die Disc am Stück lesen kann.

    python3 tools/make_packs.py romdisk pakete

`gemein` bleibt immer geladen, dazu kommt genau ein Kapitel. Vorn im Paket
stehen Texturen und Töne: sie laufen beim Laden nur durch einen Zwischenpuffer
in den Textur- und Tonspeicher. Dahinter steht in einem Block, was im
Hauptspeicher bleibt. Aufbau, alles je 4 Byte:

    "SPP1", Zahl der Dateien, davon flüchtig, Anfang und Größe des Blocks,
    größte flüchtige Datei; dann je Datei Name (24 Byte), Ort, Größe
"""
import struct
import sys
from pathlib import Path

SRC, OUT = Path(sys.argv[1]), Path(sys.argv[2])
SECTOR = 2048
COMMON = """font.tab font.tex smoke.tex glow.tex rift.tex water.tex metal.tex bark.tex grass.tex ground.tex rock.tex
    foliage.tex foliage2.tex billboard.tex hands.tex rifle.tex soldier.tex head_whitlock.tex raptor.tex fire.tex
    soldier.skn head_whitlock.skn raptor.skn rifle0.msh rifle1.msh rifle_l.msh rifle_r.msh
    palm.msh tree.msh fern.msh tuft.msh horsetail.msh giant.msh broadleaf.msh shrub.msh log.msh boulder.msh bamboo.msh
    ambient.wav rift.wav fire.wav shot.wav screech.wav bark.wav roar.wav call.wav step.wav stomp.wav reload.wav hurt.wav whistle.wav scream.wav whoosh.wav""".split()
# nur in Kapitel 2; „a:b“ heißt, dass die Datei a im Paket b heißt
SECOND = """things2.tex:things.tex shadow2.tex:shadow.tex stone.tex warrior.tex warrior2.tex priest.tex head_warrior_a.tex head_warrior_b.tex head_priest.tex
    warrior.skn priest.skn head_warrior_a.skn head_warrior_b.skn head_priest.skn valley.bin
    pyr_s.msh pyr_e.msh pyr_n.msh pyr_w.msh stairs0.msh stairs1.msh gate.msh pillar.msh
    tent0.msh tent1.msh tent2.msh totem0.msh totem1.msh totem2.msh face0.msh face1.msh face2.msh column0.msh column1.msh column2.msh basket0.msh basket1.msh basket2.msh skulls0.msh skulls1.msh skulls2.msh logs0.msh
    headdress0.msh headdress1.msh spear0.msh spear1.msh bow0.msh bow1.msh arrow0.msh arrow1.msh quiver0.msh feather0.msh bow_l.msh nock_r.msh
    bowshot.wav thunk.wav shout.wav chant.wav bolts.wav tearing.wav drums.wav""".split()
BOTH = """longneck.tex longneck.skn boom.wav""".split()


def pack(name, files):
    passing = [f for f in files if f.endswith((".tex", ".wav")) and not f.endswith("shadow.tex")]
    staying = [f for f in files if f not in passing]
    entries, body, at = [], [], -(-(24 + 32 * len(files)) // SECTOR) * SECTOR
    start = at

    def add(f, step):
        nonlocal at
        f, name = (f.split(":") * 2)[:2] if ":" in f else (f, f)
        d = (SRC / f).read_bytes()
        assert len(name) < 24, name
        entries.append(struct.pack("<24sII", name.encode(), at, len(d)))
        d += b"\0" * (-len(d) % step)
        body.append(d)
        at += len(d)
        return len(d)
    most = max([add(f, SECTOR) for f in passing] or [0])
    block = at
    for f in staying:
        add(f, 32)
    size = -(-(at - block) // SECTOR) * SECTOR
    body.append(b"\0" * (block + size - at))
    head = struct.pack("<4sIIIII", b"SPP1", len(files), len(passing), block, size, most) + b"".join(entries)
    (OUT / f"{name}.pak").write_bytes(head + b"\0" * (start - len(head)) + b"".join(body))
    print(f"Paket {name}: {len(files)} Dateien, {(block + size) / 1e6:.2f} MB, davon bleiben {size / 1e6:.2f} MB im Speicher")


OUT.mkdir(parents=True, exist_ok=True)
every = sorted(p.name for p in SRC.iterdir() if p.is_file())
second = [f.split(":")[0] for f in SECOND]
missing = [f for f in COMMON + second + BOTH if f not in every]
assert not missing, missing
first = [f for f in every if f not in COMMON + second]
pack("gemein", COMMON)
pack("kapitel1", first)
pack("kapitel2", SECOND + BOTH)
