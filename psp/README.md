# PSPonDC: Programme der PSP auf der Dreamcast

Ein Emulator, der Programme für die PSP auf der Dreamcast startet: Homebrew und die wenigen Demos, die nicht verschlüsselt sind. Er braucht
**keine Firmware**. Aus deinen Programmen macht der [Creator](../tools/gdicreator/README.md#pspondc-1) eine Dreamcast-Disc. Programme liegen nicht
im Repository.

```sh
python tools/gdicreator/gdicreator.py ORDNER --psp ZIEL --gdi --cdi        # viele, die Disc beginnt mit einer Liste
python tools/gdicreator/gdicreator.py SPIEL.iso --psp ZIEL --gdi           # eines
```

Lesbar sind `EBOOT.PBP` mit ihren Ordnern, ZIP-Dateien, ISO und CSO. **Programme aus dem Handel sind verschlüsselt.** Der Creator nennt sie und
lässt sie weg, entschlüsselt wird hier nichts. Gib nur Discs mit Programmen weiter, die du weitergeben darfst. Das Projekt hat nichts mit Sony zu
tun.

## Bedienung

| Dreamcast | PSP |
|---|---|
| A, B | Kreuz, Kreis (im Menü vertauschbar) |
| X, Y | Quadrat, Dreieck |
| L, R, Start, Stick, Steuerkreuz | dasselbe |
| L + R + Y | Select |
| L + R + Start | Menü: Tasten, Stick, Texturen, beenden, anderes Programm |

Spielstände landen gepackt auf der Memory Card.

## Technik

Nachgebaut ist nicht die ganze PSP. Was die Dreamcast selbst kann, macht sie selbst.

| Teil | Lösung |
|---|---|
| Prozessor | Recompiler von MIPS nach SH-4 (`sys/jit.c`, `sys/jit_asm.S`), die Vektoreinheit in `sys/jit_vfpu.h`. `INTERPRETER=1` baut die Fassung ohne ihn, zum Vergleich |
| Speicher | Die MMU legt die Adressen der PSP an dieselbe Stelle, ein Zugriff kostet keine Prüfung (`sys/tlb.S`). Eine Seite mit 64 KB bekommt erst Speicher, wenn ein Programm sie anfasst. Zusammen sind es etwa 12 MB statt 32. Ist das voll, geht die Seite, die am längsten niemand brauchte: Was unverändert aus einer Datei kam, wird später wieder gelesen, der Rest wartet gepackt im freien Speicher des PowerVR und des AICA (`sys/pages.c`, `sys/words.h`) |
| Funktionen | Rechnen mit `double`, `memcpy`, `memset` und das Malnehmen von Matrizen und `glVertex3f` von PSPGL werden in den Programmen erkannt und laufen direkt auf dem SH-4 (`sys/native.c`) |
| Quake | Die Fassung 2.0 zeichnet ihre Welt selbst, Punkt für Punkt. Dieser Teil wird nicht ausgeführt: `sys/quake.c` liest dieselben Listen und gibt Wände, Licht, Figuren, Himmel und Partikel als Polygone an den PowerVR. Andere Fassungen laufen ohne das, also langsam |
| Bekannte Programme | Langsame Stellen, die der Emulator an Adresse und Code wiedererkennt, rechnet er selbst: Musik und Bildausgabe von OpenTyrian (der FM-Chip läuft dort mit 22050 statt 44100 Werten in der Sekunde), das Lesen der Dateien in The Eye of Typhoon, Tonmischung und Streckenteile von WildWheels, MP3-Decoder und Tonmischung von Neon Snake, Tonmischung und Physik von Ragdoll Cannon, Wände, Böden und Ton von Duke Nukem 3D, den Ton von ThrottleX (`sys/own.c`), die Lua-Maschine von Midnight Doll (`sys/lua.c`) |
| Betriebssystem | Threads, Semaphoren, Dateien, Dialoge, Spielstände und so weiter sind in C nachgebaut (`sys/kernel.c`, `sys/hle.c`, `sys/io.c`) |
| Grafik | Die Listen für die GE werden zu Polygonen für den **PowerVR** (`sys/ge.c`, `sys/video.c`), mit Licht, Skinning, Morphing und gekrümmten Flächen. Texturen werden umgerechnet und aufgehoben; ändert sich eine ständig, geht nur der benutzte Teil hinüber |
| Ferne Modelle | In WildWheels werden Modelle, die klein im Bild sind, einmal vereinfacht und dann so gezeichnet; was ganz außerhalb liegt, entfällt (`sys/model.h`). Die Ecken vieler Streifen rechnet `sys/corner.S` in einem Zug. In allen Programmen bekommt jedes Stück einer Landschaft beim ersten Mal einen Kasten; liegt der neben dem Bild, entfällt es, solange niemand in den Speicher schreibt |
| Bildwechsel | Verpasst ein Programm den Bildwechsel um weniger als 8 ms, läuft es sofort weiter, statt auf den nächsten zu warten. Das gibt bis zur Hälfte mehr Bilder |
| Ton | Jeder Kanal und jede Stimme der SAS-Einheit wird von Stimmen des **AICA** gespielt (`sys/sound.c`, `sys/sound_hle.c`) |
| Schrift | eigene Schriften an Stelle von `flash0:/font/ltn0.pgf` bis `ltn15.pgf`, siehe unten |

### Freie Schriften

Viele Programme (alles mit intraFont, auch LuaPlayer) öffnen die Schriften der Firmware. Die gehören Sony. `font/pgf.py` macht Ersatz dafür im
selben Dateiformat aus Liberation Sans und Liberation Serif 2 (SIL Open Font License 1.1): normal, kursiv, fett und beides, je groß und klein.
Da die Lizenz den Namen schützt, heißen sie „PSPonDC Sans“ und „PSPonDC Serif“. Enthalten sind Latein mit allen europäischen Akzenten,
Griechisch, Kyrillisch und einige Zeichen, mit weichen Schatten.

- Die Breiten sind nicht die der Schriften von Sony, Zeilen können etwas kürzer oder länger werden.
- Japanische und koreanische Zeichen fehlen. Wer `jpn0.pgf` oder `kr0.pgf` öffnet, bekommt `LTN0.PGF`.
- Wer eine PSP hat, kann im Creator den Ordner mit deren Schriften angeben (`--fonts`). Sie haben Vorrang, was fehlt, kommt von hier.
- Programme, die Schriften über `sceFont` statt selbst lesen, haben davon noch nichts.

```sh
python3 psp/font/pgf.py ORDNER_MIT_LIBERATION_TTF tools/gdicreator/resources/psp/FONT     # braucht Pillow
python3 psp/font/pgf.py --show tools/gdicreator/resources/psp/FONT/LTN0.PGF bild.png
```

## Stand

**Nur in Flycast getestet, auf keiner echten Konsole.** Flycast rechnet den Cache kaum mit, eine echte Dreamcast kann also langsamer sein.

| Programm | Bilder in der Sekunde, in Flycast |
|---|---|
| FlappyBird, Breakout | 57 bis 58 |
| Pong (LuaPlayer), Menü | 59 |
| Quake | 27 bis 60, im Level meist über 30 |
| Ragdoll Cannon | Menü 60, im Level 24 bis 25, schneller lässt es sich selbst nicht laufen |
| Dungeons | 59 |
| Crown and Horde | 45 bis 59 |
| The Eye of Typhoon | Kampf 42 bis 54, beim Nachladen 28 bis 38. Vor dem Titel etwa 24 und vor dem Kampf etwa 12 Sekunden schwarz |
| OpenTyrian | 21 bis 47 |
| DOOM II | 25 bis 35, mehr als 35 zeichnet es selbst nicht |
| Big Bang Bang (Demo) | 29 bis 34 |
| Midnight Doll (Demo) | meist 28 bis 42, kurz 23, Menü 44 bis 60 |
| WildWheels 2.0.0, Rennen | 20 bis 44, beim Start und in den ersten Sekunden 15 bis 20. Kameraflug davor 16 bis 18 |
| Neon Snake | 29 bis 44 |
| Xonergy | Titel 57, im Spiel 34 bis 47 |
| Fight 4 Life | 47 bis 57 |
| 48 Hour Pong | 44 bis 48 |
| Trigonometry Wars | 34 bis 43 |
| Chronicles | 34 bis 43 |
| webfest (Demoszene) | 30 bis 39 |
| flower (Demoszene) | 20 bis 48 |
| Suicide Barbie (Demoszene) | 12 bis 30 |
| Duke Nukem 3D (Shareware) | 26 bis 31 |
| Flyer | 18 bis 20 |
| Light Cycle 3D | Menü 16 bis 25, im Spiel 8 bis 18 |
| rRootage | 15 bis 17 |
| ThrottleX | 14 bis 15, die Hälfte der Zeit rechnet seine Physik |
| Battlegrounds III | Flug über die Landschaft 14 bis 22, im Kampf 3 bis 8 |
| AsterSpace3D | 10 bis 15 |
| No Gravity (Demo) | Menü 28 bis 39, in der Mission 5 bis 7. Der Speicher reicht gerade eben, einige Texturen kommen in halber Größe |

Zu langsam zum Spielen sind No Gravity, AsterSpace3D und Battlegrounds III im Kampf, ThrottleX und rRootage sind zäh. Nicht flüssig sind auch der Kameraflug und die ersten Sekunden des Rennens in WildWheels: Dann sind sehr viele Dreiecke und alle Wagen zugleich im Bild.

NetHack und ChuckieEgg starten und zeigen ihr Bild. Voxels ist nach 45 Sekunden noch beim Aufbau seiner Welt, Buggin' Out kam im Test nicht über den Titel hinaus. 7nigma und 3D-Luck brauchen zu viel Speicher. Flyer schreibt durch einen eigenen Fehler (das Pfundzeichen seiner Schrift) in fremden Speicher und stürzte darum manchmal ab; der Emulator berichtigt diesen einen Befehl. Dazu kommen die Beispiele des PSPSDK; die meisten zeigen das erwartete Bild.

Was nicht geht:

- verschlüsselte Programme, also fast alle Spiele und Demos von einer UMD oder aus dem PlayStation Store
- Programme, die auf einmal mehr Speicher brauchen, als da ist
- Stencil und der Tiefenpuffer als Textur
- die Tastatur auf dem Bildschirm: Programme bekommen die Antwort „nichts geändert“
- Netzwerk

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C psp creator          # Programm für den Creator
make -C psp/tests            # dasselbe auf dem PC: build/psp/host EBOOT.PBP -n 300 schreibt last.ppm
make -C psp/tests sh4        # mit dem Recompiler unter qemu-sh4
make -C psp/tests words      # der Packer für ausgelagerte Seiten
cd tools/gdicreator && python3 -m pytest tests/test_psp.py
```

## Lizenz

(c) 2026 Pascal Papara, GPL v3 oder neuer. Die Schriften stehen unter der SIL Open Font License 1.1 (`OFL.TXT`, auch auf jeder Disc).
Aufbau der Daten und Arbeitsweise in `sys/quake.c` folgen dem Quellcode von Quake, (c) 1996-1997 Id Software, Inc., GPL v2 oder neuer.
Aufbau der Daten und Arbeitsweise in `sys/lua.c` folgen Lua 5.1, (c) 1994-2012 Lua.org, PUC-Rio, MIT-Lizenz, die Physik für Ragdoll Cannon in `sys/own.c` folgt Chipmunk, (c) 2007 Scott Lembcke, MIT-Lizenz.
