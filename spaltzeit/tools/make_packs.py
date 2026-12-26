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
SECOND = """""".split()                        # nur in Kapitel 2
BOTH = """longneck.tex longneck.skn""".split()


def pack(name, files):
    passing = [f for f in files if f.endswith((".tex", ".wav")) and f != "shadow.tex"]
    staying = [f for f in files if f not in passing]
    entries, body, at = [], [], -(-(24 + 32 * len(files)) // SECTOR) * SECTOR
    start = at

    def add(f, step):
        nonlocal at
        d = (SRC / f).read_bytes()
        assert len(f) < 24, f
        entries.append(struct.pack("<24sII", f.encode(), at, len(d)))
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
missing = [f for f in COMMON + SECOND + BOTH if f not in every]
assert not missing, missing
first = [f for f in every if f not in COMMON + SECOND]
pack("gemein", COMMON)
pack("kapitel1", first)
if SECOND:
    pack("kapitel2", SECOND + BOTH)
