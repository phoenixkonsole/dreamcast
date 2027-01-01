# Atari Jaguar auf der Dreamcast

Ein Emulator für Atari Jaguar und Jaguar CD, gedacht für Homebrew. Er braucht **kein BIOS** und keine andere Firmware von Atari. Module,
Programme und CDs werden mit dem [Creator](../tools/gdicreator/README.md#atari-jaguar-1) zu einer Dreamcast-Disc. Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py SPIEL.j64 --jaguar ZIEL --gdi      # ein Modul
python tools/gdicreator/gdicreator.py ORDNER --jaguar ZIEL --cdi         # viele, die Disc beginnt mit einer Liste
```

| Was | Dateien |
|---|---|
| Module | `.j64`, `.jag`, `.rom`, `.bin` bis 6 MB |
| Programme für das RAM | `.cof`, `.abs`, `.bin`, `.jag` |
| CDs | `.cue` mit `REM SESSION`, `.cdi` |

Einzeln, in ZIP-Dateien (nur Module und Programme) oder in Ordnern, bis zu 300 auf einer Disc. Gib nur Discs mit Spielen weiter, die du weitergeben darfst.

Das Projekt hat nichts mit Atari zu tun.

## Bedienung

| Dreamcast | Jaguar |
|---|---|
| A, B, X, Y | B, A, C, Option; im Menü drei andere Verteilungen |
| Steuerkreuz und Stick | Steuerkreuz |
| Start | Pause |
| R | eine Taste nach Wahl, Vorgabe 0 |
| L halten | Ziffernfeld auf dem Schirm: Steuerkreuz wählt, A drückt |
| **L + R + Start** | Menü |

Zwei Controller gehen. Im Menü: Stand sichern und laden, CD wechseln, Tasten, Bild weich oder scharf, Größe, neu starten, anderes Spiel. Texte auf Deutsch oder Englisch,
je nach Sprache der Konsole. Was ein Modul in seinem EEPROM sichert, landet auf der Memory Card.

### Spielstände

„Stand sichern“ hält das ganze Spiel an dieser Stelle fest, „Stand laden“ kehrt dorthin zurück. Es gibt einen Stand je Spiel.

- Im Speicher der Konsole liegt er immer, bis zum Ausschalten.
- Auf die **Memory Card** kommt er zusätzlich, wenn er gepackt höchstens etwa 94 KB groß ist und so viel frei ist. Bei 238 der 325 dafür
  geprüften Titel passt er auf eine leere Karte, die Hälfte braucht höchstens 17 KB. Passt er nicht, sagt das Menü, dass er nur im Speicher liegt.
- Ein Stand gilt nur für genau dieses Spiel und diese Version des Emulators. Bei CD-Spielen muss dieselbe CD eingelegt sein.

### CD wechseln

- **CDs auf derselben Disc:** im Menü „CD wechseln“, dann eine aus der Liste. Das Spiel läuft weiter und findet die neue CD im Laufwerk.
- **Eine andere Disc:** Deckel öffnen, Disc tauschen, Deckel schließen. Sind mehrere CDs darauf, fragt eine Liste. Das Spiel merkt, wie am
  Jaguar, dass das Laufwerk offen war.
- **Original-CDs und gebrannte CDs des Jaguar** kann die Dreamcast nur lesen, soweit ihr Laufwerk die zweite Sitzung mit Tonspuren freigibt. Das ist
  nicht getestet; sicher ist der Weg über den Creator.

## Technik

| Teil | Lösung |
|---|---|
| GPU und DSP | Recompiler nach SH-4 (`sys/rjit.c`, `sys/rjit_asm.S`). Register behalten im Block ihren Platz, Flags werden nur berechnet, wenn sie jemand liest. Wohin ein Zeiger führt, wird beim Übersetzen geraten und beim Ausführen einmal geprüft |
| 68000 | Recompiler nach SH-4 (`sys/m68kjit.c`), vom Saturn-Emulator dieses Projekts abgeleitet; seltene Befehle macht C68K |
| Object Processor | zeichnet zeilenweise und meist direkt in 16 Bit (`sys/op.c`) |
| Blitter | übliche Arten mit eigenen Schleifen, alles andere Punkt für Punkt (`sys/blitter.c`) |
| Warten | Schleifen, die nur warten, werden erkannt und übersprungen, auch verschachtelte: solange alles gleich ist, was sie lesen, ist nichts zu tun |
| Spielstände | alle Zustände der Chips und das RAM, gepackt mit dem Spiel selbst als Wörterbuch (`sys/state.c`) |
| Jaguar CD | die Routinen des CD-BIOS sind nachgebaut (`sys/cd.c`), ebenso der Start einer CD |
| Wellentabelle des DSP | berechnet, nicht aus dem ROM. Klänge daraus sind ähnlich, nicht gleich |

Ist die Konsole zu langsam, lässt sie Bilder aus, höchstens drei nacheinander. Reicht das nicht, läuft das Spiel langsamer und der Ton stockt.

## Stand

Die Titel der Tabelle sind frei erhältlich und liefen in Flycast. „Voll“ heißt: so schnell wie auf dem Jaguar, auch wenn dafür Bilder ausfallen.

| Art | geprüft | voll | 75–97 % | 50–74 % | unter 50 % | kein Bild |
|---|---|---|---|---|---|---|
| Spiele | 104 | 70 | 25 | 3 | 4 | 2 |
| Demos | 92 | 45 | 21 | 18 | 8 | 0 |
| Intros | 62 | 30 | 14 | 6 | 11 | 1 |
| Beispiele und Werkzeuge | 38 | 26 | 1 | 6 | 3 | 2 |
| **zusammen** | **296** | **171** | **61** | **33** | **26** | **5** |

Jeder einzelne Titel mit seinem Tempo steht in [TITEL.md](TITEL.md). Gemessen wurden je bis zu 15 Sekunden vom Start an, mit einfachen Tastendrücken, die
für alle gleich sind; die erste Sekunde zählt nicht. An anderen Stellen kann ein Spiel schneller oder langsamer sein. Durchgespielt wurde nichts. Ohne Bild
bleiben fünf: zwei verlangen ein Skunkboard, einer nimmt Grafik aus dem BIOS, bei `hvl_demo` und `blitter2` ist der Grund nicht bekannt.

Dazu kommen 29 CD-Images. Alle starten; gemessen wurden je 15 Sekunden ohne Eingaben, ein Teil davon ist Laden und Titelbild: 26 blieben in vollem Tempo, `fallen_angels_cd` kam auf 76 %, `bass_cd` kam auf 87 %, `lost_treasures_cd` kam auf 97 %.
Der CD-Wechsel über das Menü ist mit Jagtopia und Downfall in Flycast geprüft.

Außerdem liefen 47 Images von Modulen, fast alle davon Kaufspiele, je bis zu 25 Sekunden mit blinden Tastendrücken. Alle starten und kommen bis ins Menü oder ins
Spiel. Im Mittel hielten 11 das volle Tempo, 7 kamen auf 75–97 %, 21 auf 50–74 % und 8 auf 42–49 %; einzelne Szenen sind langsamer, bis etwa ein Viertel des
Tempos. Solche Images gehören nicht in dieses Repository.

Auf einer echten Konsole ist nichts davon getestet. Flycast rechnet den Cache kaum mit, eine echte Dreamcast kann also langsamer sein.

## Selbst bauen

```sh
make -C jaguar                 # mit KallistiOS, STATS=1 gibt das Tempo aus
make -C jaguar creator         # für den Creator
make -C jaguar/tests           # Emulator auf dem PC, ohne Recompiler
make -C jaguar/tests sh4       # mit Recompiler für qemu-sh4, dazu jit und jit68: Zufallsprogramme gegen den Interpreter
```

GPL v3 oder neuer. Was die Chips genau tun, folgt in manchen Punkten Virtual Jaguar (GPL v3). Der 68000 **C68K** ist von Stéphane Dallongeville
und Yabause (GPL v2 oder neuer).
