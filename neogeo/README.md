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
| 68000 | Recompiler nach SH-4 (`sys/m68kjit.c`), abgeleitet vom Saturn-Emulator des Projekts. C68K als Interpreter für den Rest und zum Vergleich |
| Z80, YM2610 | neu geschrieben (`sys/z80.c`, `sys/ym2610.c`), zwei Stimmen des AICA spielen das Ergebnis |
| Bild | der PowerVR zeichnet Sprites und Schrift als Polygone, die Farbtabellen sind seine eigenen (`sys/video.c`). Brauchen Sprites mehr als 56 Tabellen (weniger, wenn die Schrift viele braucht), kommen Texturen mit 16 Bit dazu |
| verkleinerte Sprites | in bis zu drei Stücken je Richtung, so bleiben genau die Zeilen und Spalten übrig wie beim Original. Manche Demos zeichnen nur in diese |
| Effekte mitten im Bild | Farben und Sprites, die ein Programm während des Bildes ändert, werden mit ihrer Zeile gemerkt und stückweise gezeichnet |
| große Module | Kacheln werden gepackt und in Seiten von 32 KB von der Disc nachgeladen. Bei einem Szenenwechsel hält das Spiel dafür kurz an |
| Musik der Discs | läuft als CD-Spur |

Kommt die Konsole nicht nach, lässt sie Bilder aus, höchstens zwei nacheinander. Spiel und Ton laufen weiter.

## Stand

**Nur in Flycast gemessen, nicht auf einer echten Konsole.** Flycast bildet den Zwischenspeicher des SH-4 und die Wartezeiten des Speichers nicht
nach; echte Hardware ist vermutlich langsamer. „Tempo“ ist die Geschwindigkeit von Spiel und Ton, „gezeigt“ der Anteil der 60 Bilder, der
auf den Schirm kommt, „Rechenzeit“ der Anteil der verfügbaren Zeit.

Gemessen mit **59 Homebrew-Spielen und Demos in 67 Fassungen** (acht gibt es als Modul und als Disc), je etwa 20 bis 30 Sekunden:

| Ergebnis | Fassungen |
|---|---|
| volles Tempo, mindestens 99 % der Bilder gezeigt | 55 |
| volles Tempo (mindestens 97 %), weniger Bilder gezeigt | 10 |
| zu langsam für einen Messwert in dieser Zeit | 2 |

Die Titel mit Abstrichen:

| Titel | Tempo | gezeigt | Rechenzeit | höchstens |
|---|---|---|---|---|
| Xmas 2017 (Modul) | 99,8 % | 67,9 % | 85 % | 89 % |
| Xmas 2017 | 99,8 % | 69,0 % | 84 % | 88 % |
| BioLab | 98,4 % | 85,1 % | 71 % | 105 % |
| We love Alice | 98,4 % | 87,6 % | 63 % | 85 % |
| 'DIFF' | 99,7 % | 96,3 % | 45 % | 82 % |
| Shadow League | 99,5 % | 96,4 % | 53 % | 92 % |
| Maiya | 99,3 % | 98,7 % | 22 % | 44 % |
| Maiya, Neo Geo CD | 99,4 % | 98,8 % | 21 % | 48 % |
| Sky Lance | 99,4 % | 98,9 % | 25 % | 50 % |
| Wolf3D | 97,1 % | 99,8 % | 46 % | 71 % |
| Chunky Mode, zwei Fassungen | kein Messwert | etwa zwei Drittel | – | – |

<details><summary>Alle Titel mit vollem Tempo</summary>

| Titel | Tempo | gezeigt | Rechenzeit | höchstens |
|---|---|---|---|---|
| 2 Player Tetris | 99,8 % | 99,9 % | 19 % | 26 % |
| 2048 | 99,8 % | 100,0 % | 13 % | 13 % |
| 3D Line Sprite | 99,8 % | 100,0 % | 17 % | 17 % |
| 3D Line Sprite Chain | 99,8 % | 100,0 % | 18 % | 18 % |
| 3D Line Sprite, scrolling | 99,8 % | 100,0 % | 21 % | 24 % |
| ADPCM-B Demo | 99,8 % | 100,0 % | 43 % | 51 % |
| Baja Outrun (neodrift) | 99,8 % | 99,2 % | 42 % | 56 % |
| Blutengel | 99,8 % | 100,0 % | 44 % | 49 % |
| Century XI | 99,5 % | 99,7 % | 21 % | 40 % |
| Chaos | 99,8 % | 100,0 % | 21 % | 21 % |
| Citadel | 99,0 % | 99,8 % | 42 % | 57 % |
| DATlib-Demo | 99,8 % | 100,0 % | 22 % | 38 % |
| Eira | 99,8 % | 100,0 % | 43 % | 44 % |
| ESRG | 99,8 % | 100,0 % | 52 % | 56 % |
| Fieras Fighters | 99,8 % | 99,3 % | 70 % | 89 % |
| Flappy Chicken | 99,8 % | 99,8 % | 48 % | 53 % |
| Frog Feast | 99,8 % | 100,0 % | 18 % | 22 % |
| Frog Feast, Neo Geo CD | 99,8 % | 100,0 % | 15 % | 16 % |
| Galerie 68 | 99,8 % | 100,0 % | 29 % | 45 % |
| Green Space | 99,8 % | 100,0 % | 15 % | 15 % |
| Hello (Homebrew Kit) | 99,8 % | 100,0 % | 49 % | 49 % |
| Hello (NeoDev) | 99,8 % | 100,0 % | 21 % | 21 % |
| Hello World (PeterLemon) | 99,8 % | 100,0 % | 18 % | 18 % |
| Ion Rift | 99,8 % | 100,0 % | 35 % | 48 % |
| Looptris | 99,8 % | 99,8 % | 55 % | 68 % |
| Looptris, Neo Geo CD | 99,8 % | 99,8 % | 54 % | 67 % |
| Mahjong Demo | 99,8 % | 99,7 % | 49 % | 58 % |
| Maiya Luna | 99,8 % | 99,3 % | 50 % | 63 % |
| Maiya Luna, Neo Geo CD | 99,8 % | 99,7 % | 18 % | 34 % |
| Neo 3D | 99,8 % | 100,0 % | 36 % | 38 % |
| Neo Pétanque | 99,8 % | 99,5 % | 69 % | 85 % |
| NeoDev Sprites | 99,8 % | 100,0 % | 21 % | 22 % |
| NeoThunder | 99,8 % | 100,0 % | 21 % | 30 % |
| No Signal | 99,8 % | 99,2 % | 50 % | 63 % |
| No Signal, Neo Geo CD | 99,1 % | 99,7 % | 18 % | 38 % |
| NoneOnoParty | 99,8 % | 99,9 % | 50 % | 53 % |
| Ntris 3D | 99,8 % | 100,0 % | 72 % | 74 % |
| Nyan MVS | 99,8 % | 100,0 % | 15 % | 15 % |
| Pixel Dungeon | 99,8 % | 100,0 % | 12 % | 17 % |
| Puzzle (ngdevkit) | 99,8 % | 100,0 % | 30 % | 31 % |
| Rapid Fire | 99,8 % | 100,0 % | 35 % | 36 % |
| Red Space | 99,8 % | 100,0 % | 17 % | 17 % |
| Refrain | 99,8 % | 100,0 % | 18 % | 43 % |
| Seven Wonders | 99,8 % | 99,7 % | 52 % | 65 % |
| Sky Lance, Neo Geo CD | 99,8 % | 99,6 % | 18 % | 36 % |
| Sound Loop | 99,8 % | 100,0 % | 45 % | 46 % |
| SubSpecies | 99,8 % | 100,0 % | 63 % | 66 % |
| Twister in a mirror | 99,8 % | 100,0 % | 67 % | 69 % |
| Twister in a mirror (Modul) | 99,8 % | 100,0 % | 68 % | 70 % |
| Vaporous | 99,8 % | 100,0 % | 38 % | 48 % |
| Video Dump | 99,8 % | 100,0 % | 15 % | 15 % |
| VU Meter | 99,8 % | 100,0 % | 27 % | 27 % |
| World Racer | 99,8 % | 99,8 % | 46 % | 51 % |
| Xeno Fighters | 99,8 % | 100,0 % | 54 % | 62 % |
| YM2610 Test | 99,8 % | 100,0 % | 47 % | 48 % |

</details>

Bekannte Grenzen:

- **Refrain** und **Sea Fighter** sind unfertige Spiele: Refrain endet auf der leeren Seite „How to play“, Sea Fighter zeigt Titel und steuerbares
  Schiff. Die Datei `seafighter.neo` im Projekt des Autors ist leer und bleibt schwarz, der Satz im Ordner `cartridge` läuft (99,8 % Tempo, nicht mitgezählt)
- Demos, die mit sehr vielen Farben je Zeile arbeiten (Xmas 2017, Alice, BioLab, Chunky), lassen Bilder aus
- **Ntris 3D** auf Disc hat ein defektes Tonprogramm
- Große Module laden nach: im ersten Moment einer neuen Szene können Kacheln fehlen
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
python -m pytest tools/gdicreator/tests/test_neogeo.py
```

`STATS=1` schreibt jede Sekunde die Rechenzeit in das Protokoll, `neogeo/tests/film.sh` filmt eine Disc in Flycast, `neogeo/tests/speed.py` fasst das
Protokoll zusammen.
