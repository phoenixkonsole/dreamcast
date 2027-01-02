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
| PowerPC „Gekko“ | Recompiler nach SH-4 (`sys/jit.c`, `sys/jit_asm.S`), auch für die gepaarten Gleitkommazahlen. Übersetzt wird erst, was 50-mal gelaufen ist; ungenutzter Speicher nimmt weiteren Code auf. Die MMU legt den Speicher in festem Abstand zu den Adressen des GameCube ab, ein Zugriff kostet keine Prüfung |
| Bekannte Funktionen | `memcpy`, `memset`, `strlen`, `memcmp` und andere aus den üblichen Bibliotheken werden an Länge und Prüfsumme erkannt und laufen als Code der Dreamcast (`sys/native.c`). Im Repository stehen nur diese Zahlen (`sys/native_table.h`, erzeugt mit `tools/natives.py`) |
| Grafik „Flipper“ | wird zu Polygonen für den PowerVR (`sys/gx.c`, `sys/video.c`). Farbformeln (TEV) werden auf seine Mischarten abgebildet oder in die Textur gerechnet, Texturen umgerechnet und aufgehoben (`sys/tex.c`). Kopien des Bildes zeichnet er in eine Textur |
| Bilder, die das Programm selbst malt | werden als YUV-Textur gezeigt, wenn sie sich geändert haben |
| Ton | die Mischprogramme von ASND und AESND sind nachgebaut (`sys/dsp.c`). Beide AESND-Fassungen werden erkannt. Fertige Klänge von ASND spielt der AICA mit eigenen Stimmen, aus seinem eigenen Speicher; Ströme wie Musik, und alles von AESND, werden gemischt und laufen durch einen Ring (`sys/sound.c`) |
| Schrift im ROM | die Schrift, die Programme im ROM des GameCube suchen, kommt aus dem BIOS der Dreamcast (`sys/font.c`) |
| Speicher | eine Seite (64 KB) bekommt erst beim ersten Zugriff einen Platz. Reicht er nicht, warten lange unbenutzte Seiten gepackt im freien Grafikspeicher und im Speicher des Soundchips (`sys/pages.c`), wie bei PSP und PS2 |

Ist die Dreamcast zu langsam, bekommt das Programm einen langsameren Prozessor: Die Zeit läuft weiter, es zeigt weniger Bilder.
Braucht dann der Ton allein die ganze Zeit, wird er wieder schneller, und alles läuft langsamer als die Uhr.

## Stand

Getestet mit 84 Programmen: 29 Beispiele von libogc, 24 Mal Homebrew und 31 Spiele von dolphindepot.org. **Alles nur in Flycast, nie auf einer echten Konsole.** Dort ist
es vermutlich langsamer. Tempo der ersten 53 nach 40 Sekunden, drei Programme gleichzeitig auf einem PC:

| Tempo der Uhr | Programme |
|---|---|
| voll | 38 |
| mindestens zwei Drittel | 5 |
| langsamer | 10 |

Volles Tempo der Uhr heißt nicht 60 Bilder in der Sekunde, und auch nicht, dass ein Programm brauchbar ist. Viele der Beispiele zeigen nur Text.

| Programm | Ergebnis |
|---|---|
| RetroLeague GX, GTS, Mama Bear Puzzle | volles Tempo, 60 Bilder; bei den ersten beiden nur das Menü gesehen |
| Crater Crackdown | läuft, etwa 65 % |
| Wiicross | Titelbild erst nach mehr als einer Minute. Braucht mehr Speicher, als da ist; geht nur durch die ausgelagerten Seiten |
| crafti | 3D-Welt, sehr wenige Bilder |
| meese engine | 3D-Welt nach zwei Minuten, etwa ein Sechstel des Tempos |
| Meritous | startet sehr langsam, nur der Vorspann gesehen |
| RAD-Demo | 3D-Welt unvollständig, unter einem Fünftel des Tempos: 94 000 Dreiecke je Bild |
| Beanz Player und Monitor, BlueRetro Companion | Oberfläche erscheint; ohne Dateien zum Abspielen geprüft |
| Hu-Go, ftpii, ClassiCube | starten; es fehlen ROM oder Netzwerk |
| Donut Shop | zeigt nur seine eigene Fehlermeldung: Kopien des Bildes, die der Prozessor lesen will, gibt es nicht |
| Toy Wars (ältere Fassung) | bleibt schwarz, Ursache offen |
| SpaceCadetPinball | bleibt schwarz, ihm fehlen die Daten des Spiels |
| Cubiboot, StellaGC (Linux) | gehen nicht |

### Spiele von dolphindepot.org

60 bis 150 Sekunden in Flycast, mit ein paar Tastendrücken; gesehen heißt nicht durchgespielt. Die Spiele liegen nicht im Repository.

| Spiel | So weit, Tempo der Uhr |
|---|---|
| Trogdor | Titel, voll |
| Giana's Return | Vorspann, voll |
| Super Methane Brothers | im Spiel, etwa 90 % |
| Sqrxz 1 bis 4, Xump, Fruity | Vorspann oder Menü, Xump bis zum Start, 65 bis 90 % |
| Rolling Turtles | Menü, knapp 90 % |
| Scogger | Menü, 84 % |
| Lily Skate (3D) | Titel voll, im Spiel etwa die Hälfte |
| Terri-Fried | Titel, knapp 80 % |
| Wolfenstein 3D (Shareware) | Startbild |
| Commander Keen 4 (Shareware) | Vorspann und Titel, etwa 60 % |
| Raptor (Shareware) | Vorspann, etwa ein Drittel |
| SuDokuL | im Spiel, etwa die Hälfte |
| Sonic RPG | im Spiel, nur Text, etwa die Hälfte |
| Mike Visor (3D) | im Spiel, etwa 40 % |
| Katie's Field Notes 3D | 3D-Szene, ein Bild in der Sekunde |
| Vacpyre (3D), Voxel Surge (3D) | nach ein bis zwei Minuten Titel oder erste Szene, unter einem Zehntel |
| Biplane Heroes (Shareware) | lädt noch nach zweieinhalb Minuten |
| Toy Wars | Vorspann, danach lädt es |
| Eye Dropped (3D) | ein Bild in der Sekunde, Himmel und Hand fehlen: zu viele Dreiecke |
| BrainBox (3D) | nur der Hintergrund; der Kopf hat 53 000 Dreiecke je Bild |
| Meridian Fall (Shareware) | bricht beim Laden ab: braucht mehr Speicher, als die Dreamcast hat |
| Blockamok Remix, Neverball (3D) | kein Bild in zweieinhalb Minuten |
| Nicky, Spear of Destiny | melden oder brauchen Daten, die nicht dabei sind |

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
das letzte Bit, und Ganzzahlen, mit denen als Gleitkommazahl weitergerechnet wird. `tests/natives.c` vergleicht jede erkannte Funktion mit ihrem Original.

© 2027 Pascal Papara, GPL v3 oder später.
