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
| L + R + A | Y | L | X |
| L + R + B | Z | R | Z |

Start ist Start, Steuerkreuz und Stick lenken. Der Saturn hat zwei Tasten mehr als die Dreamcast,
die liegen auf L + R + A und L + R + B. Am Arcade-Stick sind C und Z das L und R. Die Belegung steht im Menü, und beim Start eines
Spiels zeigt der Emulator den Weg dorthin. Der Controller darf in jedem Anschluss stecken. Eine vierte Belegung stellst du selbst zusammen. Der zweite Spieler nimmt den
zweiten Controller.

| Tasten | Funktion |
|---|---|
| L + R + Start | Menü |
| L + R + X | Stand speichern |
| L + R + Y | Stand laden |

Im Menü: drei Plätze für Spielstände, Tasten, Bild scharf, weich, mit Bildzeilen oder beidem, Bildgröße, Neustart, andere Disc.
Texte auf Deutsch oder Englisch, je nach Sprache der Konsole.

**Spielstände** gehen an jeder Stelle. Sie liegen im Speicher der Konsole und auf Wunsch auf einer SD-Karte am seriellen
Anschluss. Kleine Spiele behalten alle drei Plätze im Speicher. Ein Stand eines großen Spiels hat 1,5 bis 2,6 MB, dann passt nur einer
hinein: Der älteste weicht, und die Meldung sagt es. Auf eine VMU passen nur Stände unter 100 KB. Was die Spiele selbst im Speicher des
Saturn sichern, landet immer auf der VMU.

## Technik

| Teil | Lösung |
|---|---|
| zwei SH-2 | Recompiler nach SH-4 (`sys/sh2jit.c`, `sys/sh2jit_asm.S`): Blöcke über mehrere Sprünge, kleine Funktionen werden eingesetzt. Wartet ein Programm, schläft der Prozessor, auch in großen Schleifen und über Interrupts hinweg. Programme, die sich selbst umschreiben, behalten ihre Übersetzung |
| VDP1, VDP2 | Polygone und Ebenen zeichnet der PowerVR (`sys/video.c`), mit Prioritäten, Fenstern, Halbtransparenz, Zeilenfarben und drehenden Ebenen |
| 68000 | Recompiler nach SH-4 (`sys/m68kjit.c`), Seltenes macht der Interpreter C68K; wartet der Soundtreiber, kostet er keine Zeit |
| DSP der SCU | Recompiler nach SH-4 (`sys/dspjit.c`), er rechnet in einigen Spielen die 3D-Punkte |
| SCSP | 32 Stimmen auf dem AICA (`sys/scsp.c`, `sys/sound.c`), 6 dB leiser gemischt, damit laute Stellen nicht verzerren |
| Laufwerk | eigener Thread liest voraus (`sys/dcdisc.c`), Verzeichnisse bleiben im Speicher |
| BIOS | nachgebaut (`engine/yabause/bios.c`) |

Die übrige Maschine stammt aus [Yabause](https://github.com/Yabause/yabause) (GPL v2 oder neuer), gekürzt in `engine/yabause/`.

## Stand

Alles wurde **nur im Emulator Flycast** gemessen, mit 16 MB wie in der Konsole. Er bildet den Cache des SH-4 nicht nach, eine echte
Konsole ist also vermutlich langsamer. Auf echter Hardware lief es noch nie, und den Ton hat noch niemand mit den Ohren geprüft.
Ausprobiert sind 48 Programme: spielbare Demos und Filme von Demo-Discs und Homebrew. Ein vollständiges Kaufspiel war nicht
dabei, auch **Snatcher nicht**.

| Spiel | gesehen | im Mittel | volles Tempo in | langsamstes Zehntel | gezeigte Bilder je 60 | Takt der SH-2 |
|---|---|---|---|---|---|---|
| Virtua Fighter 2 | Kampf | 99 % | 95 % der Zeit | 99 % | 48 | 98 % |
| Sega Rally | Start und Fahrt | 100 % | 98 % der Zeit | 99 % | 49 | 98 % |
| Sega Touring Car | Rennen | 100 % | 96 % der Zeit | 98 % | 50 | 88 % |
| NiGHTS into Dreams | Figurenwahl, Spring Valley | 99 % | 85 % der Zeit | 94 % | 46 | 88 % |
| Sega Worldwide Soccer '97 | Menüs, Spiel | 100 % | 97 % der Zeit | 99 % | 47 | 94 % |
| Athlete Kings | 100-Meter-Lauf, Weitsprung | 100 % | 94 % der Zeit | 98 % | 40 | 88 % |
| Panzer Dragoon Zwei | Flug und Kampf im Wald | 99 % | 97 % der Zeit | 99 % | 48 | 99 % |
| Baku Baku | erste Runde | 99 % | 95 % der Zeit | 99 % | 58 | 97 % |
| Daytona USA CCE | Rennen bis zum Ergebnis | 100 % | 98 % der Zeit | 99 % | 48 | 98 % |
| Virtual-On | Kampf | 100 % | 85 % der Zeit | 94 % | 47 | 91 % |
| Tomb Raider | erste Höhle | 99 % | 97 % der Zeit | 99 % | 54 | 97 % |
| Sega Worldwide Soccer '97 (zweite Demo-CD) | Spiel | 99 % | 96 % der Zeit | 99 % | 42 | 93 % |
| Sonic 3D | Green Grove | 99 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Die Hard Arcade | erster Abschnitt | 99 % | 87 % der Zeit | 93 % | 41 | 91 % |
| World Series Baseball | Schlagtraining | 99 % | 94 % der Zeit | 98 % | 46 | 88 % |
| Clockwork Knight 2 | erster Abschnitt | 99 % | 93 % der Zeit | 99 % | 56 | 95 % |
| Golden Axe: The Duel | Kampf | 99 % | 97 % der Zeit | 99 % | 58 | 97 % |
| Sega Worldwide Soccer '98 | Menüs, Anstoß | 99 % | 93 % der Zeit | 99 % | 54 | 97 % |
| Steep Slope Sliders | Abfahrt | 100 % | 100 % der Zeit | 99 % | 57 | 99 % |
| Tech Saturn: Roommate | Vorspann | 99 % | 98 % der Zeit | 99 % | 59 | 99 % |
| Sonic R | Film | 99 % | 95 % der Zeit | 99 % | 59 | 98 % |
| The Lost World | Film | 100 % | 95 % der Zeit | 98 % | 58 | 97 % |
| NBA-Basketball | Film | 100 % | 96 % der Zeit | 99 % | 59 | 98 % |
| Enemy Zero | Film | 100 % | 99 % der Zeit | 99 % | 32 | 79 % |
| Panzer Dragoon Saga | Film | 87 % | 7 % der Zeit | 84 % | 22 | 70 % |
| Shining Force III | beide Kämpfe der Demo | 99 % | 93 % der Zeit | 98 % | 30 | 77 % |
| Grandia: Prelude | Stadt, Dungeon | 99 % | 67 % der Zeit | 89 % | 34 | 79 % |
| Burning Rangers | erste Mission | 97 % | 50 % der Zeit | 72 % | 30 | 78 % |
| The House of the Dead | erstes Kapitel | 99 % | 92 % der Zeit | 98 % | 46 | 90 % |
| WipeOut 2097 | Rennen | 99 % | 94 % der Zeit | 97 % | 48 | 93 % |
| Street Fighter Zero 2 (Demo) | Vorspann, Kampf | 99 % | 91 % der Zeit | 97 % | 48 | 91 % |
| Sonic R (Demo) | Rennen | 99 % | 72 % der Zeit | 76 % | 26 | 72 % |
| Machi | Erzählung mit Filmen | 99 % | 97 % der Zeit | 99 % | 58 | 99 % |
| Winter Heat | Film | 99 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Maria Renard's Revenge (Homebrew) | mehrere Level | 99 % | 100 % der Zeit | 99 % | 58 | 100 % |
| Sonic Z-Treme (Homebrew) | erster Abschnitt | 99 % | 99 % der Zeit | 99 % | 51 | 99 % |
| Sonic X-treme (Homebrew) | Jade Gully | 99 % | 98 % der Zeit | 99 % | 58 | 98 % |
| Fighters (Homebrew) | Kämpfe | 99 % | 100 % der Zeit | 99 % | 22 | 70 % |
| FPS (Homebrew) | Gänge | 99 % | 98 % der Zeit | 99 % | 32 | 91 % |
| Anti-Gravity Racing (Homebrew) | Rennen | 99 % | 97 % der Zeit | 99 % | 58 | 99 % |

Fünf weitere kleine Homebrew-Programme (Shooter, Voxel, Tiny Sonic, VDP2 Maze, Bullet) laufen immer in vollem Tempo. Panzer
Dragoon Zwei, Baku Baku und Sega Rally wurden auch von einer zweiten Disc probiert, mit gleichem Ergebnis. Von Sega Flash Vol. 7
laufen alle elf Einträge.

„Volles Tempo“ heißt: mindestens 97 %, jeweils über 60 Bilder gemessen. Schwarze Pausen beim Laden zählen mit. Reicht die Zeit nicht, passiert
nacheinander dies: Bilder fallen aus, höchstens drei von vier. Die beiden SH-2 bekommen weniger Takt, bis hinunter auf
69 %; manche Spiele zeichnen dann selbst weniger Bilder, bleiben aber im Tempo. Erst danach läuft das Spiel langsamer.
Am schwersten sind die großen Räume von Burning Rangers (bis hinunter auf 64 %), der Kameraflug vor dem Rennen in Sonic R, der Film im Vorspann
von Grandia (90 %) und der von Panzer Dragoon Saga.

Spielstände: Die Fassung für den PC läuft nach dem Laden Bild für Bild gleich weiter. Auf der Dreamcast-Fassung wurden Speichern und Laden mit
Die Hard Arcade, Worldwide Soccer '97, Athlete Kings, Daytona USA, Burning Rangers, Grandia und zwei Homebrew-Programmen probiert, die VMU mit einem davon.
Für die SD-Karte stand im Test nur eine Ablage im Speicher bereit, keine echte Karte.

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
