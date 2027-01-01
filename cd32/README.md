# Amiga CD32 auf der Dreamcast

Ein Emulator, der CDs und Programme für den Amiga CD32 auf der Dreamcast startet. Er braucht **kein Kickstart und keine Firmware**:
An deren Stelle steht das freie System [AROS](https://aros.org), das nichts von Commodore enthält. Die Disc macht der
[Creator](../tools/gdicreator/README.md#amiga-cd32-1). Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py ORDNER --cd32 ZIEL --gdi     # alle CDs und Programme eines Ordners
python tools/gdicreator/gdicreator.py --cd32 ZIEL --cdi            # ohne Spiel, für echte CDs
```

Lesbar sind CUE mit BIN oder WAV, CCD mit IMG und einzelne ISO-, BIN- oder IMG-Dateien. Musik der CD bleibt Musik der CD. Aus einem
Archiv (LHA, ZIP) oder Ordner mit einem Amiga-Programm macht der Creator eine startende CD. Bis zu 999 passen in die Liste einer Disc, solange der Platz reicht.
Ab 14 Titeln ist sie nach dem Alphabet geordnet, und L und R springen von Buchstabe zu Buchstabe.

## WHDLoad

Ein Archiv oder Ordner mit einem `.slave` ist eine Installation für [WHDLoad](https://www.whdload.de) und startet damit. WHDLoad selbst liegt nicht bei: Der Creator
lädt `WHDLoad_usr.lha` von whdload.de und legt es in den Zielordner. Ohne Netz nimmt er die Datei, wenn sie neben den Spielen liegt. Er liest Startoptionen aus
dem Icon und gibt Disketten (`.adf`) neben dem Slave als `Disk.1`, `Disk.2` … mit.

- Verlangt ein Slave ein Kickstart (`kick34005.a500` und ähnliche), sagt der Creator das und lässt ihn weg
- Was ein Spiel über WHDLoad sichert, liegt im Speicher und ist nach dem Ausschalten weg

## Bedienung

| Dreamcast | CD32-Pad | Joystick | Maus |
|---|---|---|---|
| Steuerkreuz | Steuerkreuz | Joystick | Joystick |
| Stick | Steuerkreuz | Maus | Maus |
| A, B | rot, blau | Feuer, zweiter Knopf | linke, rechte Maustaste |
| X, Y | grün, gelb | grün, gelb | grün, gelb |
| L, R | die beiden Schultertasten | linke, rechte Maustaste | linke, rechte Maustaste |
| Start | Play | Play | Play |

**L + R + Start** öffnet das Menü. CDs beginnen mit dem CD32-Pad, Programme aus einem Archiv mit dem Joystick. Der zweite Spieler nimmt den
zweiten Controller. Maus und Tastatur der Dreamcast gehen auch.

Im Menü: CD wechseln, andere starten, Stand sichern und laden, Controller, eine Taste der Amiga-Tastatur drücken, Bildgröße, scharf oder weich, PAL oder NTSC, Speicher
(2 bis 8 MB), Tempo zeigen, Neustart. Texte auf Deutsch oder Englisch, je nach Sprache der Konsole.

**CD wechseln:** Das Programm läuft weiter und merkt den Wechsel wie am CD32, wenn man die Klappe öffnet. Zur Wahl stehen alle CDs der Liste und die
echte CD im Laufwerk. Für eine echte CD: Deckel auf, CD hinein, Deckel zu. Ob das Laufwerk einer echten Dreamcast dabei mitspielt, ist
**nicht geprüft**, im Emulator ließ sich nur der Ablauf testen.

**Stand sichern** hält das laufende Programm an beliebiger Stelle fest, **Stand laden** holt es zurück, auch mit der CD, die dann im Laufwerk war. Einen Stand gibt es, er liegt im
Speicher und **bleibt bis zum Ausschalten**: Mit 0,1 bis 2,5 MB passt er auf keine VMU.

**Spielstände:** Was Spiele im Speicher des CD32 sichern (1 KB), landet zwei Sekunden später auf der VMU und kommt beim nächsten Start von dort zurück.

## Wünsche für einzelne Dateien

Neben den Dateien darf eine `CD32.INI` liegen. Jeder Abschnitt heißt wie eine Datei oder ein Ordner, alles darin ist freiwillig:

```ini
[Galaxians.lha]
title = Galaxians
start = Galaxians/Galaxians   ; welches Programm startet, wenn der Creator das falsche nimmt
workbench = no                ; yes: von der Workbench statt aus der Shell starten
pad = joystick                ; cd32, joystick, mouse
tv = pal                      ; ntsc: 60 Hz
memory = 8                    ; 2, 4, 6 oder 8 MB
```

## So arbeitet er

| Teil | Lösung |
|---|---|
| 68EC020 | Recompiler nach SH-4 (`sys/jit.h`), Seltenes macht der Interpreter [Musashi](../engine/musashi) |
| Takt | alles hat seine Zeit in Farbtakten: Unterbrechungen, Copper, Blitter, Ton und Laufwerk kommen als Ereignisse (`sys/machine.c`) |
| Copper, Blitter | `sys/chip.c`; der Blitter hat eigene Schleifen für die häufigen Verknüpfungen |
| Lisa (AGA) | zeichnet zeilenweise in 16-Bit-Farben, mit 256 Farben, HAM8, zwei Spielfeldern, Sprites und Farbwechseln in der Zeile (`sys/lisa.c`). Ein Bild oder eine Zeile, die der vorigen gleicht, wird nicht noch einmal gezeichnet |
| Paula | vier Stimmen, 44,1 kHz (`sys/paula.c`) |
| Akiko | Umwandlung von Punkten in Bitebenen, Laufwerk, Speicher für Spielstände (`sys/akiko.c`) |
| Warten | Schleifen, die nur auf eine Bildzeile, den Blitter, eine Taste oder eine Unterbrechung warten, werden erkannt und übersprungen (`sys/poll.c`) |
| Speicherstand | alle Register und der Speicher, in Blöcken zu 64 KB gepackt (`sys/state.c`) |
| CD | ein eigener Thread liest voraus, Musikspuren spielt das Laufwerk der Dreamcast (`sys/dcdisc.c`) |
| Kickstart | AROS, Zweig für den Amiga, in dreizehn Dateien geändert: `aros/aros.diff`, gebaut mit `aros/build.sh` |

Reicht die Zeit nicht, fallen erst Bilder aus, höchstens drei von vier, und bei mehr als acht Hundertstelsekunden Rückstand sechs von sieben. Das Programm und der Ton behalten so lange wie möglich ihr Tempo.

## Was probiert wurde

257 frei verteilte Spiele und Demos zeigen ihr Bild. Auf der Dreamcast laufen alle im Durchschnitt mit vollem Tempo (mindestens 99 %), 235 zugleich mit mindestens 48 von 50 Bildern in der Sekunde;
aufwendige zeigen weniger Bilder, am wenigsten `ays-puls` mit 18. Dazu kommen 106 Demos als WHDLoad-Installation, alle im Durchschnitt mit vollem Tempo, 90 davon mit mindestens 48 Bildern. Einzelne Sekunden sind langsamer, am stärksten bei `Sanity_NotAgain` mit 87 %. Acht weitere Installationen liefen nicht. Gemessen ist das in Flycast, **nicht auf einer echten Konsole**, und nur über die ersten 36 bis 120 Sekunden. Alle Titel: [GETESTET.md](GETESTET.md).

Rund 150 weitere Archive laufen nicht: Sie verlangen einen PowerPC, eine FPU oder einen 68030, fremde Bibliotheken oder Daten, die nicht dabei sind, oder sie stürzen ab.

## Was fehlt

- **Kaufspiele wurden nicht probiert.** Getestet ist nur, was frei verteilt werden darf. AROS ist nicht das Kickstart: Programme, die
  sich auf dessen Innenleben verlassen, können stehen bleiben
- einzelne Disketten (ADF) ohne WHDLoad, und Speicherstände, die das Ausschalten überleben
- das Filmmodul (FMV) des CD32
- ein Prozessor mit FPU oder MMU, 68030 und darüber
- der genaue Takt des Prozessors und seines Zwischenspeichers: Programme, die Zeiten abzählen, können anders laufen

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C cd32                        # build/cd32/cd32.elf
make -C cd32 creator                # Programm und Bootsektor für den Creator
make -C cd32 NAME=-align ALIGN=1    # sucht Zugriffe, die ein echter SH-4 ablehnt und Flycast nicht
make -C cd32/tests                  # Fassung für den PC: build/cd32/host, macht Bilder und Ton
make -C cd32/tests jit-test         # vergleicht den Recompiler mit Musashi, mit zufälligen Programmen
make -C cd32/tests picture-test     # Bilder, wie sie nur AGA kann: Fenster, verdoppelte Zeilen und Sprites, Farben lesen
python cd32/tests/cdtest.py ORDNER  # Test-CDs für CD-Wechsel, Musik, Ton, Pad, Maus, Tastatur und Spielstand
cd32/aros/build.sh ORDNER           # das freie Kickstart aus dem Quelltext, etwa 3 GB
python -m pytest tools/gdicreator/tests/test_cd32.py
```

`STATS=1` schreibt jede Sekunde Zeiten auf die serielle Schnittstelle, `PROFILE=n` misst vor Bild n, `KEYS="300:red 500:lmb"` drückt Tasten,
`MENU="m.dda"` die des Menüs.

## Lizenz

Der Emulator steht unter der GPL v3, Musashi unter der MIT-Lizenz, AROS unter der AROS Public License 1.1 und teils der LGPL. Die Texte liegen auf jeder
Disc. „Amiga“ und „CD32“ sind Marken ihrer Inhaber, die mit diesem Projekt nichts zu tun haben.
