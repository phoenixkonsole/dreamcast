# GameCube auf der Dreamcast

Ein Emulator, der Homebrew für den GameCube auf der Dreamcast startet. Er braucht **kein BIOS**. Aus deinen Programmen macht der
[Creator](../tools/gdicreator/README.md#gamecube-1) eine Dreamcast-Disc. Programme liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py PROGRAMM.dol --gamecube ZIEL --gdi     # ein Programm
python tools/gdicreator/gdicreator.py ORDNER --gamecube ZIEL --cdi           # viele, die Disc beginnt mit einer Liste
```

Lesbar sind `.dol`, `.elf`, Disc-Images (`.iso`, `.gcm`), ZIP-Dateien und Ordner. Was neben dem Programm in seinem Ordner liegt, sieht es auf
einer SD-Karte. In der Oberfläche heißt der Punkt „GameCube“. Gib nur Discs mit Programmen weiter, die du weitergeben darfst.

**Kommerzielle Spiele sind nicht das Ziel.** Der GameCube rechnet mit 486 MHz und hat 40 MB Speicher, die Dreamcast hat 200 MHz und 16 MB. Den
Tonprogrammen dieser Spiele wird nur geantwortet, sie bleiben stumm. Ausprobiert wurde keines, auch keine Demo-Disc von Nintendo.

Das Projekt hat nichts mit Nintendo zu tun.

## Bedienung

| Dreamcast | GameCube |
|---|---|
| A, B, X, Y, Start, Stick, L, R | dasselbe |
| L + Start | Z |
| Steuerkreuz | Steuerkreuz, im Menü umstellbar auf C-Stick oder linken Stick |
| **L + R + Start** | Menü: Steuerkreuz, Texturen, anderes Programm |

Bis zu vier Controller. Texte auf Deutsch oder Englisch, je nach Sprache der Konsole. Was ein Programm auf seine SD-Karte schreibt, landet
gepackt auf der Memory Card der Dreamcast. Eine Memory Card des GameCube gibt es nicht.

## Technik

| Teil | Lösung |
|---|---|
| PowerPC „Gekko“ | Recompiler nach SH-4 (`sys/jit.c`, `sys/jit_asm.S`), auch für die gepaarten Gleitkommazahlen. Die MMU legt den Speicher in festem Abstand zu den Adressen des GameCube ab, ein Zugriff kostet keine Prüfung |
| Bekannte Funktionen | `memcpy`, `memset`, `strlen`, `memcmp` und andere aus den üblichen Bibliotheken werden an Länge und Prüfsumme erkannt und laufen als Code der Dreamcast (`sys/native.c`). Im Repository stehen nur diese Zahlen (`sys/native_table.h`, erzeugt mit `tools/natives.py`) |
| Grafik „Flipper“ | wird zu Polygonen für den PowerVR (`sys/gx.c`, `sys/video.c`). Farbformeln (TEV) werden auf seine Mischarten abgebildet oder in die Textur gerechnet, Texturen umgerechnet und aufgehoben (`sys/tex.c`). Kopien des Bildes zeichnet er in eine Textur |
| Bilder, die das Programm selbst malt | werden als YUV-Textur gezeigt, wenn sie sich geändert haben |
| Ton | die Mischprogramme von ASND und AESND sind nachgebaut (`sys/dsp.c`). Fertige Klänge von ASND spielt der AICA mit eigenen Stimmen, aus seinem eigenen Speicher; Ströme wie Musik, und alles von AESND, werden gemischt und laufen durch einen Ring (`sys/sound.c`) |
| Speicher | eine Seite (64 KB) bekommt erst beim ersten Zugriff einen Platz. Reicht er nicht, warten lange unbenutzte Seiten gepackt im freien Grafikspeicher und im Speicher des Soundchips (`sys/pages.c`), wie bei PSP und PS2 |

Ist die Dreamcast zu langsam, bekommt das Programm einen langsameren Prozessor: Die Zeit läuft weiter, es zeigt weniger Bilder.

## Stand

Getestet mit 53 Programmen: 29 Beispiele von libogc und 24 Mal Homebrew. **Alles nur in Flycast, nie auf einer echten Konsole.** Dort ist
es vermutlich langsamer. Tempo nach 40 Sekunden, drei Programme gleichzeitig auf einem PC:

| Tempo der Uhr | Programme |
|---|---|
| voll | 38 |
| mindestens zwei Drittel | 2 |
| mindestens die Hälfte | 2 |
| langsamer | 11 |

Volles Tempo der Uhr heißt nicht 60 Bilder in der Sekunde, und auch nicht, dass ein Programm brauchbar ist. Viele der Beispiele zeigen nur Text.

| Programm | Ergebnis |
|---|---|
| RetroLeague GX, GTS, Mama Bear Puzzle | volles Tempo, 60 Bilder; bei den ersten beiden nur das Menü gesehen |
| Crater Crackdown | läuft, etwa 65 % |
| Wiicross | Titelbild erst nach mehr als einer Minute. Braucht mehr Speicher, als da ist; geht nur durch die ausgelagerten Seiten |
| crafti | 3D-Welt, etwa ein Drittel des Tempos |
| meese engine | 3D-Welt nach zwei Minuten, etwa ein Sechstel des Tempos |
| Meritous | startet sehr langsam, nur der Vorspann gesehen |
| RAD-Demo | 3D-Welt unvollständig, unter einem Fünftel des Tempos: 94 000 Dreiecke je Bild |
| Beanz Player und Monitor, BlueRetro Companion | Oberfläche erscheint; ohne Dateien zum Abspielen geprüft |
| Hu-Go, ftpii, ClassiCube | starten; es fehlen ROM oder Netzwerk |
| Donut Shop | zeigt nur seine eigene Fehlermeldung: Kopien des Bildes, die der Prozessor lesen will, gibt es nicht |
| Toy Wars | bleibt schwarz, Ursache offen |
| SpaceCadetPinball | bleibt schwarz, ihm fehlen die Daten des Spiels |
| Cubiboot, StellaGC (Linux) | gehen nicht |

Disc-Images sind mit einem selbst gebauten geprüft, das ein Homebrew-Programm enthält, und die Liste mit vier Programmen.

Was fehlt: Netzwerk, Memory Card, Ton für AX (kommerzielle Spiele), Bump-Mapping und andere indirekte Texturen, Kopien des Bildes für den Prozessor.

## Bauen und testen

```sh
make -C gamecube creator                  # baut die Dateien für den Creator, braucht KallistiOS
make -C gamecube/tests all sh4 natives    # build/gamecube/host auf dem PC, dasselbe mit Recompiler in qemu-sh4, Vergleiche
build/gamecube/host PROGRAMM.dol -n 600 -s 300,599 -o ORDNER
gamecube/tests/measure.sh ORDNER NAME 30 PROGRAMM.dol...     # Flycast: Tempo und Bilder
```

`tests/jit.c` vergleicht übersetzten Code mit dem Interpreter, an zufälligen Programmen. Eine Abweichung ist bekannt: bei seltenen Gleitkommarechnungen
das letzte Bit. `tests/natives.c` vergleicht jede erkannte Funktion mit ihrem Original.

© 2027 Pascal Papara, GPL v3 oder später.
