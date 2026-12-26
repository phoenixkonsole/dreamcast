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

## Karte von Spearhead: `EALA`, Version 21

Wie Version 18, aber ohne Lump 13: Alles danach hat eine um eins kleinere
Nummer. `convert.lumps()` gibt beiden die Nummern von Version 18. Das Lichtraster
hat Schritte von 80 statt 32 Einheiten. Die Bewegungen (`.skc`) haben Version 14
mit eigenem Aufbau, siehe `Movement.spearhead()` in `tools/mohdata/anims.py`.
Geprüft an den beiden Karten der Mehrspieler-Demo.

`convert.joined()` fügt Flächen zusammen, die Material, Lichtseite, Ebene und
Blätter teilen: 26020 → etwa 20000 auf Druckkammern, bei gleichem Flächeninhalt.

## Ausgabe des Konverters

`map.dat` (nur das Bild): `MOH4`, Zahl der Abschnitte, Größe, 0, dann Tabelle
aus Kennung, Offset und Länge. Die Strukturen stehen in `sys/moh_map.h`. Baum,
Sichtbarkeit und Kollision nimmt das Programm aus der Engine. `VERT` ist in
Stücke zu 4096 Eckpunkten geteilt, eine Fläche liegt immer ganz in einem Stück.

Figuren (`tools/mohdata/figures.py`): `FMSH` nennt je `.skd` (Hash des Namens) ihre
Flächen in `FSRF`. Ein Eckpunkt in `FVRT` hat 10 Byte: Position in 1/32 relativ
zu seinem Knochen, Texturkoordinaten, Richtung, Knochen. Hängt er an zwei
Knochen, steht der zweite Anteil in `FXTR`. `FMAT` ordnet Shader den Materialien
zu. Reicht eine Figur weiter, als 1/32 erlaubt, nennt `FMSH`,
um wie viele Stellen die Einheit gröber ist. Die Zahl der Eckpunkte sinkt über die Detailstufen, die in den `.skd` stehen.

Für die Ferne haben Modelle (`Part`) und Figuren (`FSRF`) eine zweite, gröbere
Liste von Ecken (`farIndexes`) gleich hinter der ersten. Sie benutzt dieselben
Eckpunkte: bei Modellen die ersten `farVerts`, bei Figuren die, deren Knochen
nicht das Bit 128 trägt.

`LGRD`: das Lichtraster der Karte (Lumps 17 bis 19) in Schritten von 128 × 128 ×
64 statt 32 Einheiten (Spearhead: 160 × 160 × 80), je Säule nur der Bereich mit Licht.

Effekte und Anzeigen (`tools/mohdata/sprites.py`): zwei Seiten 256 × 256 mit 8 Bit je
Bildpunkt, die erste für Effekte, die zweite für Anzeigen und Schrift. `SPAG`
nennt die Nummer der ersten Seite, `PALT` die Paletten, `SPRT` je Bild (32 Byte)
Hash des Namens und Ausschnitt, `FONT` je Zeichen x, y, Breite und Höhe. `EFFT`
ist Text: je Effekt eine Zeile mit dem Hash, seine Befehle aus der `.tik`, dann
eine leere Zeile.

`title.565`, `briefing.565`: 640 × 480 Bildpunkte RGB565 ohne Kopf.

`map.tex`: alle Texturen nacheinander, auf 32 Byte aufgefüllt, VQ-komprimiert
(2048 Byte Codebuch, dann ein Byte je 2 × 2 Texel in Twiddled-Reihenfolge).
Die Seiten der Effekte und Anzeigen stehen fertig sortiert ohne Codebuch darin.

`sounds.dat` (`tools/mohdata/sounds.py`): `MOHS`, Zahl der Töne, Bytes, 0, dann je Ton
Hash des Namens, Offset, Abtastwerte und Rate, nach dem Hash geordnet. Danach
Yamaha-ADPCM (4 Bit, unteres Halbbyte zuerst), auf 32 Byte aufgefüllt, höchstens
65498 Werte je Ton. Der Chip begrenzt eine Änderung auf 32767. Der Packer meidet
größere, sonst bliebe das Signal danach verschoben.

`streams.dat` (`tools/mohdata/streams.py`): was beim Spielen von der Disc kommt.
`MOHV`, Zahl der Einträge, Rate der Stimmen (16 Bit) und der Musik (16 Bit), Bytes je
Block einer Seite. Je Eintrag, nach dem Hash geordnet: Hash des Namens, Sektor (24 Bit)
und Lautstärke (8 Bit, 200 = unverändert), Abtastwerte je Seite (30 Bit), Musik (1 Bit),
Stereo (1 Bit). Ab dem nächsten Sektor Yamaha-ADPCM, jedes Stück beginnt an einer
Sektorgrenze. Musik füllt ganze Blöcke, bei Stereo abwechselnd links und rechts, und
endet still, damit sie von vorn beginnen kann. `music/KARTE.mus/STIMMUNG` nennt die
Geräusche der Umgebung.

`main/pak0.pk3` (`tools/mohdata/pack.py`): was die Spiellogik liest, in der Reihenfolge
des Ladens. Die Karte darin enthält nur Kollision, Entities und Sichtbarkeit.
`ubersound/` nennt nur Töne dieser Karte, die es gibt oder die ein Skript erwähnt.
Skripte und Modelle stehen ohne Kommentarzeilen und Einzüge darin.

`main/anims.dat` (`sys/moh_bake.cpp`): alle Bewegungen der Figuren in einer
Datei, Aufbau in `sys/moh_anim.h`.
