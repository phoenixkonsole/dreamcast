#!/usr/bin/env python3
"""Prüft die englische Fassung: Zu jedem Text gibt es eine, keine steht umsonst da,
alle Zeichen stehen in der Schrift, und jede Zeile passt auf den Bildschirm.

    python3 tests/texts.py ../build/spaltzeit/romdisk/font.tab"""
import re
import struct
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"
STRING = r'"(?:[^"\\]|\\.)*"'
JOINED = rf'{STRING}(?:\s*{STRING})*'
SAME = {"GAME OVER", "A Dreamcast game by Pascal Papara", "SPALTZEIT", "Vietnam, 1968", "Mabon", "<", ">", "v", "%d / %d", "%d m", "%s – %s", "%s", "Brandt", "Sgt. Whitlock", "Ruiz",
        "Kowalski", "Dale", "Miller", "Pilot", "Morcant", "Merlin", "Captain Reed", "Ada", "Colonel Ashcombe", "Pfc. Weiss", "Lt. Callahan", "Cpl. Moreno", "MG 42", "Mira", "VESTA", "%s: %d", "Stick", "Y / A", "X / B", "W / S", "A / D", "R", "L", "C", "START", "Esc", "Akhar sethu! Mar okhuun … sethu mar!", ""}


def value(s):
    return "".join(p[1:-1] for p in re.findall(STRING, s)).replace("\\n", "\n").replace('\\"', '"')


def strings(s):
    return [value(m) for m in re.findall(JOINED, s)]


def code(name):
    return re.sub(r"(?m)(?<!:)//.*$", "", (SRC / name).read_text())


lines, cards, goals, other = set(), set(), set(), set()
for name in ("story.h", "night.h", "valley.h", "ice.h", "city.h", "war.h", "shore.h", "impact.h", "neon.h", "ring.h"):
    s = re.sub(r"(?m)^#include.*$", "", code(name))
    found = set(strings(s))
    names = {value(m[0]) for m in re.findall(rf'\{{({STRING}), ({STRING})\}}', s)}
    lines |= {value(m[1]) for m in re.findall(rf'\{{({STRING}), ({STRING})\}}', s)}
    for m in re.findall(r"GOALS\[\] = \{(.*?)\};", s, re.S):
        goals |= set(strings(m))
    for m in re.findall(r"Card \w+\[\] = \{(.*?)\n\};", s, re.S):
        cards |= set(strings(m))
    other |= names
    rest = found - names - lines - goals - cards
    assert not rest, f"{name}: nicht zugeordnet {rest}"
for name in ("render.cpp", "town.inc", "field.inc", "strand.inc", "impact.inc", "neon.inc", "ring.inc", "main.cpp"):
    s = code(name)
    for m in re.findall(r"(?:\btext\(|\bbar\(|\btr\(|\bloading\(|CHAPTERS\[\] = |TITLES\[\] = |says\[\] = |HELP\[\]\[3\] = |\boption\(|\bs = \")[^;]*;", s):
        other |= set(strings(m))
table = [(value(a), value(b)) for a, b in re.findall(rf'(?m)^    \{{({STRING}), ({STRING})\}},$', (SRC / "text.cpp").read_text())]
de = dict(table)
bad = []
if len(de) != len(table):
    bad.append("doppelte Einträge")
every = lines | cards | goals | other
bad += [f"ohne Übersetzung: {t!r}" for t in sorted(every - SAME - set(de))]
bad += [f"überflüssig: {t!r}" for t in sorted(set(de) - every)]

font = Path(sys.argv[1]).read_bytes()
advance = {chr(c): a for c, x, y, w, a in struct.iter_unpack("<HBBBB", font[4:])}
advance["\n"] = 0


def widest(t, k):
    return max(sum(advance.get(c, 0) for c in l) * k for l in t.split("\n"))


for t in every | set(de.values()):
    if odd := set(t) - set(advance):
        bad.append(f"nicht in der Schrift: {odd} in {t!r}")
for a in every:
    for t in {a, de.get(a, a)}:
        if a in cards and (widest(t, 1.1) > 620 or 196 + 27 * 1.1 * (t.count("\n") + 1) > 470):
            bad.append(f"Karte zu groß ({widest(t, 1.1):.0f}): {t!r}")
        if a in goals and widest(t, 1) > 590:
            bad.append(f"Ziel zu breit ({widest(t, 1):.0f}): {t!r}")
        if a in lines and widest(t, .85) > 540 * 2.9:
            bad.append(f"Untertitel zu lang: {t!r}")
        if a in lines and len(t.encode()) >= 160:
            bad.append(f"Untertitel sprengt den Puffer: {t!r}")
        if a in other and widest(t, .7) > 600:
            bad.append(f"zu breit ({widest(t, .7):.0f}): {t!r}")
print("\n".join(bad) if bad else f"Texte: {len(table)} übersetzt, alle in der Schrift, alle passen")
sys.exit(bool(bad))
