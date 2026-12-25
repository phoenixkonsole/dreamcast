# Formate

Little Endian. „Geprüft“ heißt: an den Daten der Demo nachgerechnet.

## Karte der Demo: `2015`, Version 18

Kopf: Kennung, Version, Prüfsumme, dann je Lump Offset und Länge.

| Lump | Inhalt | Größe je Eintrag |
|---|---|---:|
| 0 | Shader: Name, Flags, Inhalt, Unterteilung, Maske | 140 |
| 1 | Ebenen | 16 |
| 2 | Lightmaps 128 × 128 RGB, höchstens 127 (doppelt gerechnet) | 49152 |
| 3 | Flächen (wie Quake III, dazu Unterteilung) | 108 |
| 4 / 5 | Eckpunkte / Indizes | 44 / 4 |
| 6 / 7 | Brushes / Flächen der Blätter | 4 |
| 8 / 9 | Blätter / Knoten | 64 / 36 |
| 11 / 12 | Brush-Seiten / Brushes | 12 |
| 14 / 15 / 16 | Modelle / Entities / Sichtbarkeit | 40 / – / – |
| 23 / 24 | Gelände / Gelände der Blätter | 388 / 2 |
| 25 / 26 / 27 | Licht statischer Modelle (RGB) / Modelle / Modelle der Blätter | 3 / 164 / 2 |

Gelände: 512 × 512 Einheiten, 9 × 9 Höhen `[y][x]` ab Byte 304, je 2 Einheiten
über der Grundhöhe. Der Ursprung zählt in 64er-Schritten und liegt **nicht** auf
einem 512er-Raster. Geprüft: Alle 681 gemeinsamen Kanten stimmen exakt überein.

Statische Modelle: Eckpunkte der `.skd` brauchen die Achsentauschung
(x, y, z) → (z, x, y). Geprüft an den Maßen in den `QUAKED`-Zeilen.

## Ausgabe des Konverters

`map.dat` (nur das Bild): `MOH2`, Zahl der Abschnitte, Größe, 0, dann Tabelle
aus Kennung, Offset und Länge. Die Strukturen stehen in `sys/moh_map.h`. Baum,
Sichtbarkeit und Kollision nimmt das Programm aus der Engine. `VERT` ist in
Stücke zu 4096 Eckpunkten geteilt, eine Fläche liegt immer ganz in einem Stück.

`map.tex`: alle Texturen nacheinander, auf 32 Byte aufgefüllt, VQ-komprimiert
(2048 Byte Codebuch, dann ein Byte je 2 × 2 Texel in Twiddled-Reihenfolge).

`main/pak0.pk3` (`tools/pack.py`): was die Spiellogik liest, in der Reihenfolge
des Ladens. Die Karte darin enthält nur Kollision, Entities und Sichtbarkeit.

`main/anims.dat` (`sys/moh_bake.cpp`): alle Bewegungen der Figuren in einer
Datei, Aufbau in `sys/moh_anim.h`.
