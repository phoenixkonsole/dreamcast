# Neo Geo auf der Dreamcast

Ein Emulator für Discs des **Neo Geo CD** und für Module des Neo Geo (**AES** und MVS). Er braucht **kein BIOS und keine Firmware** des
Originals: die Aufrufe, die Spiele an das BIOS richten, sind neu geschrieben (`sys/bios.c`, `sys/bios.S`), die Schrift dafür auch. Dreamcast Port by
Pascal Papara.

Aus deinen Spielen macht der [Creator](../tools/gdicreator/README.md#neo-geo-1) eine Dreamcast-Disc. Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py SPIEL --neogeo ZIEL --gdi      # ein Spiel
python tools/gdicreator/gdicreator.py ORDNER --neogeo ZIEL --cdi     # viele, die Disc beginnt mit einer Liste
python tools/gdicreator/gdicreator.py --neogeo ZIEL --cdi            # nur der Emulator, für CDs des Neo Geo CD
```

Lesbar sind `.neo`-Dateien, ROM-Sätze von Modulen als ZIP oder Ordner und Images von Discs (CUE, CCD, ISO). Verschlüsselte Sätze gehen nur
als `.neo`, dort sind sie schon entschlüsselt. Gib nur Discs mit Spielen weiter, die du weitergeben darfst.

Das Projekt hat nichts mit SNK zu tun.

## Bedienung

| Dreamcast | Neo Geo (Vorgabe) |
|---|---|
| A, B, X, Y | A, B, C, D, im Menü umstellbar |
| Start | Start |
| L + Start | Select |
| Steuerkreuz oder Stick | Stick |

Zwei Spieler. **L + R + Start** öffnet das Menü: Tasten, Land, Heimkonsole oder Automat, neu starten, anderes Spiel, **Disc wechseln**. Texte
auf Deutsch oder Englisch, je nach Sprache der Konsole. Was Spiele auf der Speicherkarte des Neo Geo sichern, landet auf der Memory Card.

## Disc wechseln

Im Menü „Disc wechseln“, Deckel öffnen, andere Disc einlegen, Deckel schließen. Es geht mit weiteren Discs des Creators und mit CDs des Neo
Geo CD selbst, in beliebiger Folge. In Flycast erprobt: Emulator ohne Spiel → Image einer Neo-Geo-CD → Disc mit zwei Spielen, und zurück.

## Technik

| Teil | Lösung |
|---|---|
| 68000 | Recompiler nach SH-4 (`sys/m68kjit.c`), abgeleitet vom Saturn-Emulator des Projekts. C68K als Interpreter für den Rest und zum Vergleich. Bei einer neuen Szene wird nur ein Teil sofort übersetzt, sonst stünden Bild und Ton still |
| Z80, YM2610 | neu geschrieben (`sys/z80.c`, `sys/ym2610.c`), zwei Stimmen des AICA spielen das Ergebnis |
| Bild | der PowerVR zeichnet Sprites und Schrift als Polygone, die Farbtabellen sind seine eigenen (`sys/video.c`). Brauchen Sprites mehr als 56 Tabellen (weniger, wenn die Schrift viele braucht), kommen komprimierte Texturen dazu, deren Farbbuch die Farbtabelle ist |
| verkleinerte Sprites | in bis zu drei Stücken je Richtung, so bleiben genau die Zeilen und Spalten übrig wie beim Original. Manche Demos zeichnen nur in diese |
| Effekte mitten im Bild | Farben und Sprites, die ein Programm während des Bildes ändert, werden mit ihrer Zeile gemerkt und stückweise gezeichnet |
| große Module | Was nicht in den Speicher passt, packt der Creator dichter: in Zeilen und mit Huffman-Codes, die für das ganze Modul gelten (`sys/small.c`). Der Rest kommt in Seiten von 32 KB von der Disc. Fehlt bei einem Szenenwechsel noch viel, bleibt das letzte Bild kurz stehen; Spiel und Ton laufen weiter |
| Musik der Discs | läuft als CD-Spur |

Kommt die Konsole nicht nach, lässt sie Bilder aus, höchstens zwei nacheinander. Spiel und Ton laufen weiter.

## Stand

**Nur in Flycast gemessen, nicht auf einer echten Konsole.** Flycast bildet den Zwischenspeicher des SH-4 und die Wartezeiten des Speichers nicht
nach; echte Hardware ist vermutlich langsamer. „Tempo“ ist die Geschwindigkeit von Spiel und Ton, „gezeigt“ der Anteil der 60 Bilder, der
auf den Schirm kommt, „Rechenzeit“ der Anteil der verfügbaren Zeit.

Gemessen mit **59 Homebrew-Spielen und Demos in 67 Fassungen** (acht gibt es als Modul und als Disc), je etwa 20 bis 30 Sekunden:

| Ergebnis | Fassungen |
|---|---|
| mindestens 99 % Tempo und 99 % der Bilder gezeigt | 67 |
| weniger | 0 |

Der Ton setzte in der ganzen Messung ein einziges Mal kurz aus, bei Maiya (Modul).

<details><summary>Alle Titel</summary>

| Titel | Tempo | gezeigt | Rechenzeit | höchstens |
|---|---|---|---|---|
| 2 Player Tetris | 99,8 % | 100,0 % | 20 % | 23 % |
| 2048 | 99,8 % | 100,0 % | 16 % | 17 % |
| 3D Line Sprite | 99,8 % | 100,0 % | 18 % | 18 % |
| 3D Line Sprite Chain | 99,8 % | 100,0 % | 18 % | 19 % |
| 3D Line Sprite, scrolling | 99,8 % | 100,0 % | 22 % | 25 % |
| ADPCM-B Demo | 99,8 % | 100,0 % | 41 % | 51 % |
| Baja Outrun (neodrift) | 99,8 % | 99,9 % | 44 % | 71 % |
| BioLab | 99,8 % | 99,5 % | 73 % | 97 % |
| Blutengel | 99,8 % | 100,0 % | 45 % | 50 % |
| Century XI | 99,8 % | 99,8 % | 22 % | 35 % |
| Chaos | 99,8 % | 100,0 % | 22 % | 22 % |
| Chunky Mode | 99,8 % | 99,5 % | 60 % | 64 % |
| Chunky Mode, HiColor | 99,8 % | 99,6 % | 61 % | 65 % |
| Citadel | 99,7 % | 99,1 % | 44 % | 62 % |
| DATlib-Demo | 99,8 % | 100,0 % | 17 % | 21 % |
| 'DIFF' | 99,8 % | 100,0 % | 40 % | 68 % |
| Eira | 99,8 % | 100,0 % | 43 % | 44 % |
| ESRG | 99,8 % | 100,0 % | 53 % | 57 % |
| Fieras Fighters | 99,7 % | 99,8 % | 67 % | 86 % |
| Flappy Chicken | 99,8 % | 100,0 % | 48 % | 54 % |
| Frog Feast | 99,8 % | 100,0 % | 18 % | 20 % |
| Frog Feast, Neo Geo CD | 99,8 % | 100,0 % | 16 % | 17 % |
| Galerie 68 | 99,8 % | 99,8 % | 34 % | 52 % |
| Green Space | 99,8 % | 100,0 % | 16 % | 16 % |
| Hello (Homebrew Kit) | 99,8 % | 100,0 % | 50 % | 50 % |
| Hello (NeoDev) | 99,8 % | 100,0 % | 21 % | 22 % |
| Hello World (PeterLemon) | 99,8 % | 100,0 % | 19 % | 19 % |
| Ion Rift | 99,8 % | 100,0 % | 49 % | 76 % |
| Looptris | 99,8 % | 100,0 % | 57 % | 69 % |
| Looptris, Neo Geo CD | 99,8 % | 99,7 % | 56 % | 67 % |
| Mahjong Demo | 99,8 % | 100,0 % | 49 % | 53 % |
| Maiya | 99,8 % | 99,5 % | 22 % | 37 % |
| Maiya Luna | 99,8 % | 100,0 % | 51 % | 59 % |
| Maiya Luna, Neo Geo CD | 99,8 % | 100,0 % | 16 % | 21 % |
| Maiya, Neo Geo CD | 99,8 % | 100,0 % | 19 % | 26 % |
| Neo 3D | 99,8 % | 100,0 % | 36 % | 39 % |
| Neo Pétanque | 99,8 % | 100,0 % | 70 % | 80 % |
| NeoDev Sprites | 99,8 % | 100,0 % | 22 % | 23 % |
| NeoThunder | 99,8 % | 100,0 % | 22 % | 29 % |
| No Signal | 99,8 % | 99,8 % | 51 % | 60 % |
| No Signal, Neo Geo CD | 99,2 % | 100,0 % | 17 % | 38 % |
| NoneOnoParty | 99,8 % | 100,0 % | 51 % | 52 % |
| Ntris 3D | 99,8 % | 100,0 % | 73 % | 74 % |
| Nyan MVS | 99,8 % | 100,0 % | 15 % | 16 % |
| Pixel Dungeon | 99,8 % | 100,0 % | 13 % | 15 % |
| Puzzle (ngdevkit) | 99,8 % | 100,0 % | 30 % | 31 % |
| Rapid Fire | 99,8 % | 100,0 % | 36 % | 37 % |
| Red Space | 99,8 % | 100,0 % | 18 % | 18 % |
| Refrain | 99,8 % | 100,0 % | 20 % | 44 % |
| Seven Wonders | 99,8 % | 100,0 % | 53 % | 57 % |
| Shadow League | 99,9 % | 99,4 % | 53 % | 68 % |
| Sky Lance | 99,8 % | 99,8 % | 24 % | 37 % |
| Sky Lance, Neo Geo CD | 99,8 % | 100,0 % | 19 % | 28 % |
| Sound Loop | 99,8 % | 100,0 % | 46 % | 47 % |
| SubSpecies | 99,8 % | 100,0 % | 55 % | 57 % |
| Twister in a mirror | 99,8 % | 100,0 % | 68 % | 70 % |
| Twister in a mirror (Modul) | 99,8 % | 100,0 % | 70 % | 71 % |
| Vaporous | 99,8 % | 100,0 % | 39 % | 49 % |
| Video Dump | 99,8 % | 100,0 % | 15 % | 15 % |
| VU Meter | 99,8 % | 100,0 % | 28 % | 28 % |
| We love Alice | 99,8 % | 100,0 % | 47 % | 48 % |
| Wolf3D | 99,8 % | 99,4 % | 48 % | 71 % |
| World Racer | 99,8 % | 100,0 % | 47 % | 51 % |
| Xeno Fighters | 99,8 % | 100,0 % | 55 % | 64 % |
| Xmas 2017 | 99,8 % | 100,0 % | 89 % | 95 % |
| Xmas 2017 (Modul) | 99,8 % | 100,0 % | 91 % | 95 % |
| YM2610 Test | 99,8 % | 100,0 % | 48 % | 49 % |

</details>

Bekannte Grenzen:

- **Refrain** und **Sea Fighter** sind unfertige Spiele: Refrain endet auf der leeren Seite „How to play“, Sea Fighter zeigt Titel und steuerbares
  Schiff. Die Datei `seafighter.neo` im Projekt des Autors ist leer und bleibt schwarz, der Satz im Ordner `cartridge` läuft (99,8 % Tempo, nicht mitgezählt)
- Demos, die mit sehr vielen Farben je Zeile arbeiten (Xmas 2017, BioLab), brauchen in Flycast bis zu 97 % der Zeit; auf echter Hardware lassen sie vermutlich Bilder aus
- **Ntris 3D** auf Disc hat ein defektes Tonprogramm
- Sehr große Module laden noch nach. Bei Citadel können im ersten Moment einer neuen Szene einzelne Kacheln fehlen; bei Shadow League kommen Töne von der Disc und können beim ersten Mal etwas später einsetzen
- Große Module brauchen im Disc Creator länger, mit 64 MB Grafik etwa eine Minute
- Kommerzielle Spiele wurden nicht getestet, Mehrspieler über Kabel gibt es nicht

## Ersatz für das, was im BIOS steckt

- **Schrift:** Das Neo Geo CD hat beim Start schon Buchstaben und einfarbige Kacheln im Speicher, manche Demos verlassen sich darauf. Sie sind neu
  gezeichnet (`sys/bios.c`). NoneOnoParty zeigt damit seine Laufschrift, SubSpecies seine Texte am Rand, BioLab und World Racer das „DECRUNCHING“
- **Start am Automaten:** 2048 wartet darauf, dass das BIOS eines Automaten den Start meldet. Solche Module erkennt der Emulator und schaltet selbst auf
  „Automat“ um, auch wenn im Menü „Heim“ steht. Unter den getesteten Modulen trifft das nur auf 2048 zu

## Sea Patrol

`demo/` enthält ein kleines eigenes Spiel als Ersatz für die unfertigen ROMs: ein U-Boot, drei Gewässer, vier Arten von Gegnern und am Ende jeder Stufe
ein großer Fisch. Programm, Bilder und Töne entstehen aus dem Quelltext, GPL v2 oder später, du darfst es also weitergeben. Steuerkreuz bewegt,
A gehalten schießt, Start macht Pause, die Blase mit dem P verstärkt den Schuss.

```sh
make -C neogeo/demo           # build/neogeo/demo/SeaPatrol.neo, braucht m68k-linux-gnu-gcc und sdcc
python tools/gdicreator/gdicreator.py build/neogeo/demo/SeaPatrol.neo --neogeo ZIEL --gdi
```

In Flycast: 99,8 % Tempo, alle Bilder gezeigt, 21 % Rechenzeit. Auf einem echten Neo Geo startet es nicht, denn die Kennung, die dessen BIOS in jedem
Modul verlangt, ist Programmcode von SNK und fehlt absichtlich.

## Bauen und testen

```sh
source $KOS_BASE/environ.sh
make -C neogeo                # build/neogeo/neogeo.elf
make -C neogeo creator        # Programm und Startsektor für den Creator
make -C neogeo/tests          # Referenz für den PC: build/neogeo/host SPIEL -f 600 -p 300:60 -o BILD
make -C neogeo/tests parts    # prüft die Stücke der Sprites gegen die Tabellen der Konsole
make -C neogeo jit-test       # build/neogeo/jit.elf: Recompiler gegen Interpreter, auf der Dreamcast
python -m pytest tools/gdicreator/tests/test_neogeo.py
```

`STATS=1` schreibt jede Sekunde die Rechenzeit in das Protokoll, `neogeo/tests/film.sh` filmt eine Disc in Flycast, jedes Bild genau einmal und mit der Uhr der Konsole, `neogeo/tests/speed.py` fasst das
Protokoll zusammen.
