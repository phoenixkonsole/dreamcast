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
| Bild | der PowerVR zeichnet Sprites und Schrift als Polygone, die Farbtabellen sind seine eigenen (`sys/video.c`). Hat ein Bild mehr als 56 Tabellen, kommen Texturen mit 16 Bit dazu |
| verkleinerte Sprites | in bis zu drei Stücken je Richtung, so bleiben genau die Zeilen und Spalten übrig wie beim Original. Manche Demos zeichnen nur in diese |
| Effekte mitten im Bild | Farben und Sprites, die ein Programm während des Bildes ändert, werden mit ihrer Zeile gemerkt und stückweise gezeichnet |
| große Module | Kacheln werden gepackt und in Seiten von 32 KB von der Disc nachgeladen. Bei einem Szenenwechsel hält das Spiel dafür kurz an |
| Musik der Discs | läuft als CD-Spur |

Kommt die Konsole nicht nach, lässt sie Bilder aus, höchstens zwei nacheinander. Spiel und Ton laufen weiter.

## Stand

**Nur in Flycast gemessen, nicht auf einer echten Konsole.** Flycast bildet den Zwischenspeicher des SH-4 und die Wartezeiten des Speichers nicht
nach; echte Hardware ist vermutlich langsamer. „Tempo“ ist die Geschwindigkeit von Spiel und Ton, „gezeigt“ der Anteil der 60 Bilder, der
auf den Schirm kommt, „Rechenzeit“ der Anteil der verfügbaren Zeit.

<!-- table -->

Bekannte Grenzen:

- **NoneOnoParty**, ein Intro von 4 KB, zeigt keine Laufschrift: es benutzt Buchstaben aus dem BIOS von SNK
- Demos, die mit sehr vielen Farben je Zeile arbeiten (Xmas 2017, Alice, BioLab, Chunky), lassen Bilder aus
- **Ntris 3D** auf Disc hat ein defektes Tonprogramm
- Große Module laden nach: im ersten Moment einer neuen Szene können Kacheln fehlen
- Kommerzielle Spiele wurden nicht getestet, Mehrspieler über Kabel gibt es nicht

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
