# Sega Saturn auf der Dreamcast

Ein Emulator, der Spiele des Sega Saturn auf der Dreamcast startet. Er braucht **kein BIOS**: Was die Spiele von der
Firmware erwarten, ist nachgebaut. Aus deinem eigenen Disc-Image macht der
[Creator](../tools/gdicreator/README.md#sega-saturn-1) eine Dreamcast-Disc. Spieldaten liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py SPIEL.cue --saturn ZIEL --gdi     # mit deinem Spiel
python tools/gdicreator/gdicreator.py --saturn ZIEL --cdi               # ohne Spiel, für echte Saturn-CDs
```

Lesbar sind CUE mit BIN oder WAV, CCD mit IMG und einzelne ISO-, BIN- oder IMG-Dateien. Musik der Disc bleibt
Musik der Disc.

## Echte Saturn-CDs

Nach dem Start fragt eine Disc ohne Spiel nach einer Saturn-CD: Deckel auf, CD hinein, Deckel zu. Mit einem Spiel auf der
Disc geht dasselbe im Menü unter „Andere Disc einlegen“. Ob das Laufwerk einer echten Dreamcast dabei mitspielt, ist
**nicht geprüft**. Im Emulator ließ sich nur der Ablauf testen.

## Bedienung

| Dreamcast | Abenteuer (Vorgabe) | Sechs Tasten | Rennspiel |
|---|---|---|---|
| A | A | A | C |
| B | B | B | B |
| X | C | X | A |
| Y | X | Y | Y |
| L, R | L, R | C, Z | L, R |

Start ist Start, Steuerkreuz und Stick lenken. Eine vierte Belegung stellst du selbst zusammen. Der zweite Spieler nimmt den
zweiten Controller.

| Tasten | Funktion |
|---|---|
| L + R + Start | Menü |
| L + R + X | Stand speichern |
| L + R + Y | Stand laden |

Im Menü: drei Plätze für Spielstände, Tasten, Bild scharf, weich, mit Bildzeilen oder beidem, Bildgröße, Neustart, andere Disc.
Texte auf Deutsch oder Englisch, je nach Sprache der Konsole.

**Spielstände** gehen an jeder Stelle. Sie liegen im Speicher der Konsole und auf Wunsch auf einer SD-Karte am seriellen
Anschluss. Auf eine VMU passen nur kleine Stände, weil ein Stand oft mehrere hundert KB hat. Was die Spiele selbst
im Speicher des Saturn sichern, landet immer auf der VMU.

## Technik

| Teil | Lösung |
|---|---|
| zwei SH-2 | Recompiler nach SH-4 (`sys/sh2jit.c`, `sys/sh2jit_asm.S`): Blöcke über mehrere Sprünge, kleine Funktionen werden eingesetzt. Wartet ein Programm, schläft der Prozessor, auch in großen Schleifen und über Interrupts hinweg |
| VDP1, VDP2 | Polygone und Ebenen zeichnet der PowerVR (`sys/video.c`), mit Prioritäten, Fenstern, Halbtransparenz, Zeilenfarben und drehenden Ebenen |
| 68000 | Recompiler nach SH-4 (`sys/m68kjit.c`), Seltenes macht der Interpreter C68K; wartet der Soundtreiber, kostet er keine Zeit |
| SCSP | 32 Stimmen auf dem AICA (`sys/scsp.c`, `sys/sound.c`), 6 dB leiser gemischt, damit laute Stellen nicht verzerren |
| Laufwerk | eigener Thread liest voraus (`sys/dcdisc.c`), Verzeichnisse bleiben im Speicher |
| BIOS | nachgebaut (`engine/yabause/bios.c`) |

Die übrige Maschine stammt aus [Yabause](https://github.com/Yabause/yabause) (GPL v2 oder neuer), gekürzt in `engine/yabause/`.

## Stand

Alles wurde **nur im Emulator Flycast** gemessen. Er bildet den Cache des SH-4 nicht nach, eine echte Konsole ist also vermutlich
langsamer. Auf echter Hardware lief es noch nie, und den Ton hat noch niemand mit den Ohren geprüft. Ausprobiert sind ein
Homebrew-Spiel und die fünf spielbaren Demos der Demo-Disc „Sega Flash Vol. 2“. Ein vollständiges Kaufspiel war nicht dabei, auch
**Snatcher nicht**.

| Spiel | im Spiel gesehen | Tempo |
|---|---|---|
| Maria Renard's Revenge (Homebrew) | mehrere Level, Game Over, Titelmenü | 100 %, bei Überblendungen 60 bis 90 % |
| Baku Baku | erste Runde gegen Piggy | 82 % |
| Panzer Dragoon Zwei | Flug und Kampf im Wald | 50 bis 70 % |
| Sega Worldwide Soccer '97 | Menüs, Taktik, Anpfiff und Spiel | Menüs 100 %, im Spiel 45 bis 60 % |
| Athlete Kings | 100-Meter-Lauf bis ins Ziel | 27 bis 48 % |
| NiGHTS into Dreams | Figurenwahl, Spring Valley | vorher 55 bis 100 %, im Level 32 bis 37 % |

Wird es langsam, fallen Bilder aus, höchstens drei von vier. Danach wird das Spiel selbst langsamer.

Spielstände: Bei allen sechs lief das Spiel in der Fassung für den PC nach dem Laden Bild für Bild gleich weiter. Auf der Dreamcast-Fassung
wurden Speichern und Laden mit einem Spiel probiert, SD-Karte und VMU dafür noch nicht.

Es fehlen: Stimmen, die einander modulieren (FM, sie klingen vereinfacht), die Effekte des Soundchips, Mosaik und andere seltene
Bildfunktionen, Erweiterungsmodule mit mehr Speicher, Filmkarte, Maus, Lenkrad und Mehrspieleradapter.

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C saturn                      # build/saturn/saturn.elf
make -C saturn creator              # Programm und Bootsektor für den Creator
make -C saturn jit-test             # vergleicht den Recompiler mit dem Interpreter
make -C saturn/tests                # Referenzfassung für den PC, macht Bilder
python -m pytest tools/gdicreator/tests/test_saturn.py
```

`STATS=1` schreibt Zeiten auf die serielle Schnittstelle, `PROFILE=n` misst ab Bild n, `KEYS="300:start 500:a"` drückt Tasten.
`saturn/tests/disc` enthält eine Test-Disc, die ganz aus diesem Projekt stammt.
