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
| VDP1, VDP2 | Polygone und Ebenen zeichnet der PowerVR (`sys/video.c`), mit Prioritäten, Fenstern, Halbtransparenz, Zeilenfarben und drehenden Ebenen. Ein Bild, das dem vorigen gleicht, wird nicht noch einmal gezeichnet: viele Spiele liefern nur 20 oder 30 neue je Sekunde |
| 68000 | Recompiler nach SH-4 (`sys/m68kjit.c`), Seltenes macht der Interpreter C68K; wartet der Soundtreiber, kostet er keine Zeit, auch wenn das Spiel nebenher Musik in den Tonspeicher schiebt |
| DSP der SCU | Recompiler nach SH-4 (`sys/dspjit.c`), er rechnet in einigen Spielen die 3D-Punkte. Ist er fast ständig beschäftigt und die Konsole im Rückstand, bekommt auch er weniger Takt |
| krumme Adressen | ein echter SH-4 bricht ab, wo der Saturn weitermacht: `sys/odd.c` fängt das ab (Dragon Ball Z liest beim Laden so) |
| SCSP | 32 Stimmen auf dem AICA (`sys/scsp.c`, `sys/sound.c`), 6 dB leiser gemischt, damit laute Stellen nicht verzerren |
| Laufwerk | eigener Thread liest voraus (`sys/dcdisc.c`), Verzeichnisse bleiben im Speicher |
| BIOS | nachgebaut (`engine/yabause/bios.c`) |

Die übrige Maschine stammt aus [Yabause](https://github.com/Yabause/yabause) (GPL v2 oder neuer), gekürzt in `engine/yabause/`.

## Stand

Alles wurde **nur im Emulator Flycast** gemessen, mit 16 MB wie in der Konsole. Er bildet den Cache des SH-4 nicht nach, eine echte
Konsole ist also vermutlich langsamer. Von einer echten Dreamcast gibt es bisher eine Rückmeldung (Will Fowler, Version 1.9): Burning Rangers
startete dort von einem CDI, lief aber sehr langsam. Neuere Versionen sind auf echter Hardware noch nicht erprobt.
Ausprobiert sind 85 Programme: spielbare Demos und Filme von Demo-Discs und Homebrew. Manche Titel kamen von
mehreren Discs. Ein vollständiges Kaufspiel war nicht dabei, auch **Snatcher nicht**.

| Spiel | gesehen | im Mittel | volles Tempo in | langsamstes Zehntel | gezeigte Bilder je 60 | Takt der SH-2 |
|---|---|---|---|---|---|---|
| Virtua Fighter 2 | Kampf | 100 % | 96 % der Zeit | 99 % | 48 | 99 % |
| Sega Rally | Start und Fahrt | 99 % | 97 % der Zeit | 99 % | 49 | 97 % |
| Sega Rally (PAL-Disc) | Fahrt | 99 % | 100 % der Zeit | 98 % | 53 | 97 % |
| Sega Rally (dritte Disc) | Fahrt | 100 % | 100 % der Zeit | 98 % | 54 | 98 % |
| Sega Touring Car | Rennen | 100 % | 97 % der Zeit | 99 % | 47 | 93 % |
| NiGHTS into Dreams | Figurenwahl, Spring Valley | 99 % | 89 % der Zeit | 96 % | 47 | 93 % |
| Sega Worldwide Soccer '97 | Menüs, Spiel | 99 % | 97 % der Zeit | 99 % | 49 | 96 % |
| Sega Worldwide Soccer '97 (zweite Disc) | Spiel | 99 % | 98 % der Zeit | 99 % | 51 | 96 % |
| Sega Worldwide Soccer '98 | Menüs, Spiel | 100 % | 94 % der Zeit | 99 % | 56 | 96 % |
| World League Soccer '98 | Spiel | 99 % | 92 % der Zeit | 98 % | 53 | 95 % |
| Athlete Kings | 100-Meter-Lauf, Weitsprung | 100 % | 90 % der Zeit | 97 % | 38 | 86 % |
| Panzer Dragoon Zwei | Flug und Kampf im Wald | 100 % | 96 % der Zeit | 99 % | 49 | 99 % |
| Panzer Dragoon Zwei (zweite Disc) | Flug und Kampf im Wald | 99 % | 96 % der Zeit | 98 % | 49 | 99 % |
| Baku Baku | erste Runde | 99 % | 96 % der Zeit | 99 % | 58 | 98 % |
| Baku Baku (zweite Disc) | erste Runde | 99 % | 94 % der Zeit | 99 % | 58 | 97 % |
| Daytona USA CCE | Rennen bis zum Ergebnis | 100 % | 96 % der Zeit | 98 % | 44 | 98 % |
| Virtual-On | Kampf | 99 % | 84 % der Zeit | 95 % | 47 | 89 % |
| Tomb Raider | erste Höhle | 100 % | 98 % der Zeit | 98 % | 50 | 96 % |
| Sonic 3D | Green Grove | 99 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Sonic 3D (zweite Disc) | Green Grove | 99 % | 98 % der Zeit | 99 % | 59 | 99 % |
| Die Hard Arcade | erster Abschnitt | 100 % | 97 % der Zeit | 99 % | 50 | 97 % |
| Die Hard Arcade (zweite Disc) | erster Abschnitt | 100 % | 97 % der Zeit | 99 % | 50 | 96 % |
| World Series Baseball | Schlagtraining | 99 % | 97 % der Zeit | 99 % | 57 | 98 % |
| Clockwork Knight 2 | erster Abschnitt | 99 % | 96 % der Zeit | 99 % | 57 | 97 % |
| Golden Axe: The Duel | Kampf | 99 % | 95 % der Zeit | 99 % | 58 | 97 % |
| Steep Slope Sliders | Abfahrt | 99 % | 100 % der Zeit | 99 % | 58 | 99 % |
| The House of the Dead | erstes Kapitel | 99 % | 95 % der Zeit | 98 % | 46 | 89 % |
| Burning Rangers | erste Mission | 100 % | 92 % der Zeit | 97 % | 57 | 93 % |
| Grandia: Prelude | Stadt, Dungeon | 99 % | 96 % der Zeit | 99 % | 39 | 97 % |
| WipeOut 2097 | Rennen | 99 % | 95 % der Zeit | 99 % | 51 | 96 % |
| Shining Force III (Demo-Disc) | zweiter Kampf, am Wasserfall | 80 % | 29 % der Zeit | 65 % | 23 | 73 % |
| Shining Force III, Szenario 1 (Flash Vol. 23) | erster Kampf, auf dem Zug | 99 % | 93 % der Zeit | 98 % | 33 | 80 % |
| Street Fighter Zero 2 | Vorspann, Kampf | 99 % | 92 % der Zeit | 97 % | 52 | 92 % |
| Sonic R | Rennen | 100 % | 97 % der Zeit | 98 % | 33 | 93 % |
| Sonic Jam | Menü, Sonic | 100 % | 92 % der Zeit | 98 % | 56 | 95 % |
| Machi | Erzählung mit Filmen | 99 % | 98 % der Zeit | 98 % | 52 | 97 % |
| Darius II | erster Abschnitt | 99 % | 98 % der Zeit | 99 % | 59 | 99 % |
| Dragon Ball Z | Kampf (Belegung „Sechs Tasten“) | 99 % | 83 % der Zeit | 93 % | 43 | 84 % |
| DonPachi | erster Abschnitt | 99 % | 96 % der Zeit | 99 % | 56 | 96 % |
| Jungle Park | Demo | 99 % | 100 % der Zeit | 99 % | 59 | 99 % |
| Cotton 2 | Spiel | 99 % | 98 % der Zeit | 99 % | 58 | 97 % |
| Maria | Vorspann | 99 % | 100 % der Zeit | 99 % | 56 | 99 % |
| Princess Crown | Spiel | 99 % | 100 % der Zeit | 99 % | 59 | 99 % |
| Ninpen Manmaru | Spiel | 99 % | 95 % der Zeit | 98 % | 55 | 96 % |
| Hansha de Spark! | Spiel | 99 % | 91 % der Zeit | 99 % | 56 | 94 % |
| Solo Crisis | Spiel | 99 % | 94 % der Zeit | 99 % | 57 | 97 % |
| Roommate | Vorspann | 99 % | 97 % der Zeit | 99 % | 58 | 98 % |
| Enemy Zero | Film | 100 % | 100 % der Zeit | 99 % | 59 | 98 % |
| Enemy Zero (zweite Disc) | Film | 99 % | 100 % der Zeit | 99 % | 59 | 100 % |
| Panzer Dragoon Saga | Film | 99 % | 100 % der Zeit | 99 % | 58 | 98 % |
| Sonic R | Film | 100 % | 95 % der Zeit | 99 % | 56 | 95 % |
| Sonic R (zweite Disc) | Film | 99 % | 100 % der Zeit | 99 % | 58 | 99 % |
| The Lost World | Film | 100 % | 96 % der Zeit | 99 % | 57 | 96 % |
| NBA-Basketball | Film | 100 % | 96 % der Zeit | 98 % | 57 | 96 % |
| Winter Heat | Film | 99 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Rockman X3 | Film | 99 % | 98 % der Zeit | 99 % | 58 | 99 % |
| NiGHTS into Dreams | Film | 99 % | 98 % der Zeit | 98 % | 58 | 99 % |
| Gekka Mugentan Torico | Film | 99 % | 98 % der Zeit | 99 % | 59 | 99 % |
| Last Bronx | Film | 99 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Resident Evil | Film | 99 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Dragon Force | Film | 100 % | 98 % der Zeit | 99 % | 59 | 99 % |
| WipeOut 2097 | Film | 99 % | 98 % der Zeit | 99 % | 58 | 99 % |
| Duke Nukem 3D | Film | 100 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Sega Touring Car | Film | 99 % | 99 % der Zeit | 99 % | 59 | 99 % |
| Pro Yakyuu Team mo Tsukurou! | Film | 99 % | 100 % der Zeit | 99 % | 56 | 99 % |
| Grandia | Film | 99 % | 99 % der Zeit | 98 % | 56 | 98 % |
| Maria Renard's Revenge (Homebrew) | mehrere Level | 99 % | 100 % der Zeit | 99 % | 58 | 99 % |
| Sonic Z-Treme (Homebrew) | erster Abschnitt | 99 % | 98 % der Zeit | 99 % | 44 | 98 % |
| Sonic X-treme (Homebrew) | Jade Gully | 99 % | 97 % der Zeit | 99 % | 57 | 97 % |
| Fighters (Homebrew) | Kämpfe | 99 % | 98 % der Zeit | 99 % | 33 | 89 % |
| Anti-Gravity Racing (Homebrew) | Rennen | 99 % | 86 % der Zeit | 94 % | 27 | 79 % |
| FPS (Homebrew) | Gänge | 100 % | 90 % der Zeit | 98 % | 32 | 90 % |
| Fighting Vipers | Kampf | 99 % | 93 % der Zeit | 98 % | 24 | 75 % |
| Marvel Super Heroes | Kampf | 99 % | 96 % der Zeit | 99 % | 57 | 98 % |
| Silhouette Mirage | Spiel | 99 % | 100 % der Zeit | 99 % | 59 | 98 % |
| Tomb Raider (japanische Demo-Disc) | erste Höhle | 99 % | 99 % der Zeit | 99 % | 53 | 96 % |
| Tactics Formula | Spiel | 99 % | 87 % der Zeit | 88 % | 47 | 90 % |
| Shiroki Majo | Spiel | 99 % | 100 % der Zeit | 99 % | 59 | 99 % |
| Gekitotsu Koushien | Spiel | 99 % | 87 % der Zeit | 86 % | 51 | 93 % |
| Shiroki Majo | Film | 99 % | 100 % der Zeit | 99 % | 59 | 99 % |

Fünf weitere kleine Homebrew-Programme (Shooter, Voxel, Tiny Sonic, VDP2 Maze, Bullet) laufen immer in vollem Tempo.

„Volles Tempo“ heißt: mindestens 97 %, jeweils über 60 Bilder gemessen. Schwarze Pausen beim Laden zählen mit. Reicht die Zeit nicht, passiert
nacheinander dies: Bilder fallen aus, höchstens drei von vier. Die beiden SH-2 bekommen weniger Takt, bis hinunter auf
69 %; manche Spiele zeichnen dann selbst weniger Bilder, bleiben aber im Tempo. Erst danach läuft das Spiel langsamer.
Am schwersten ist der zweite Kampf von Shining Force III (meist 65 bis 80 %), danach Tactics Formula. Betritt ein Spiel einen neuen
Abschnitt, kann es einmal kurz stocken, weil neue Programmteile übersetzt werden (Burning Rangers: eine Viertelsekunde beim Missionsstart).
„Gezeigte Bilder“ zählt auch die mit, die dem vorigen gleichen.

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
make -C saturn NAME=-align ALIGN=1  # sucht Zugriffe, die ein echter SH-4 ablehnt und Flycast nicht
make -C saturn/tests                # Referenzfassung für den PC, macht Bilder
python -m pytest tools/gdicreator/tests/test_saturn.py
```

`STATS=1` schreibt Zeiten auf die serielle Schnittstelle, `PROFILE=n` misst ab Bild n, `KEYS="300:start 500:a"` drückt Tasten.
`saturn/tests/disc` enthält eine Test-Disc, die ganz aus diesem Projekt stammt.
