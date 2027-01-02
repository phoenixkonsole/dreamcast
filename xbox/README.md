# Xbox auf der Dreamcast

Ein Emulator für die erste Xbox, als Programm für die Dreamcast. **Ein Experiment am Anfang**: Kleine Homebrew läuft, drei Arcade-Spiele
kommen bis ins laufende Spiel (mit 1 bis 12 Bildern in der Sekunde, in Zeitlupe), andere bis zu Menü oder Ladebild. Getestet ist alles nur im Emulator
Flycast und mit der PC-Version, **nichts auf einer echten Dreamcast**. Programme und Daten von Microsoft sind nicht dabei, und es braucht kein BIOS.

Discs baut der Creator, siehe [tools/gdicreator](../tools/gdicreator/README.md): `gdicreator.py ORDNER --xbox ZIEL --gdi`.

## Wie es geht

Spiele bringen Direct3D und DirectSound selbst mit, sie stecken fest in ihrem Programm. Ein Treiber auf der Höhe von DirectX hätte also nichts, wo
er ansetzen kann. Eine Stufe tiefer geht es: Was die Bibliotheken an Grafikchip, Tonchip und Kernel schicken, ist bei allen gleich.

| Teil der Xbox | hier | Dateien |
|---|---|---|
| Prozessor (Pentium III) | JIT-Übersetzer nach SH-4, mit x87, MMX und SSE; seltene Befehle macht ein Interpreter | `sys/jit*.{c,h,S}`, `sys/x86.c` |
| Kernel | wie bei Wine: seine Funktionen sind nachgebaut, das Programm ruft sie über seine Importtabelle | `sys/krnl.c`, `sys/fs.c` |
| Grafikchip NV2A | Treiber: liest den Befehlspuffer und gibt Dreiecke und Texturen an den PowerVR | `sys/nv2a.c`, `sys/gpu.c`, `sys/vsh.c`, `sys/video.c` |
| Tonchip | Treiber: seine Stimmen laufen auf Kanälen des AICA; AC97 als einfacher Strom | `sys/apu.c`, `sys/sound.c` |
| Gamepads (USB) | die Controller der Dreamcast | `sys/usb.c` |
| 64 MB Speicher | 11 MB, mit der MMU in Stücken zu 64 KB | `sys/mem.c`, `sys/pack.h` |

MMX und SSE rechnet der SH-4. Der PowerVR kann nur zeichnen und gibt Ergebnisse nicht brauchbar zurück.

**Speicher.** Ein Stück belegt erst Platz, wenn das Programm hineinschreibt. Wird es eng, geht zuerst, was unverändert auf der Disc liegt. Was lange
niemand braucht, wird gepackt; beides, Gepacktes und was sich nicht packen lässt, kommt zuerst in den Grafikspeicher, solange dort 1 MB für Texturen frei
bleibt (mehr, wenn das einmal nicht gereicht hat). Die gepackte Fassung bleibt nach dem Auspacken in den Lücken liegen: Kommt ein Stück unverändert wieder an
die Reihe, muss es nicht noch einmal gepackt werden.

**Nativer Code statt Übersetzung.** Ganze Funktionen des Programms durch eigene zu ersetzen geht, wo man sie sicher erkennt. Die Funktionen des Kernels und
das Kopieren mit `rep movs` sind von Anfang an nativ. In `sys/native.h` stehen dazu Schleifen, die Microsofts Compiler in Programme einsetzt: `strcmp`, `strlen`, `strcpy`,
und das Ende von Ogg Vorbis, wo aus floats Töne werden. Erkannt werden sie an ihren Bytes. Nativ laufen alle Runden außer der letzten; die macht der übersetzte Code, damit Register und
Flags stimmen. Direct3D so zu ersetzen würde wenig bringen: In den gemessenen Spielen liegt die Zeit nicht dort, sondern beim Zeichnen, im Speicher und im Spiel selbst.
Mehr als einzelne Funktionen bringen Muster, die überall vorkommen: x87-Rechnungen, die mit floats anfangen und als float enden, rechnet der Übersetzer mit floats
statt mit doubles. Zwischenergebnisse sind dann so genau wie bei SSE, also etwas ungenauer als beim x87 mit 53 Bit; Vergleiche und ganze Zahlen bekommen weiter den double.

## Steuerung

| Dreamcast | Xbox |
|---|---|
| A, B, X, Y, Steuerkreuz, Stick, L, R | ebenso |
| Start | Start |
| Start + Y | Back |
| Start + X / Start + B | weiße / schwarze Taste |
| L + R + Start | Menü: weiter, anderes Programm |

Der zweite Stick fehlt. Was Programme auf der Festplatte sichern, ist nach dem Ausschalten weg.

## Was probiert ist

In Flycast, am 2.1.2027. „Bilder“ sind die gezeigten je Sekunde, abgelesen an je einem Lauf.

| Programm | Ergebnis |
|---|---|
| nxdk-Beispiel hello, xaudio | läuft; der Ton ist nicht mit den Ohren geprüft |
| nxdk-Beispiel triangle | läuft, 30 Bilder |
| nxdk-Beispiel SDL2 | läuft, 12 Bilder |
| nxdk-Beispiel mesh | läuft, 20 Bilder |
| Mutant Storm | Logo und Menü mit 40 bis 60 Bildern; nach rund 20 Sekunden Laden im ersten Raum, dort anfangs 7 bis 12, später 3 bis 5 Bilder, in Zeitlupe |
| Bankshot Billiards | Logo mit 60, Menüs mit 20 bis 30 Bildern; der Tisch mit allen Kugeln, der Anstoß rollt; meist 2 bis 4 Bilder |
| Bejeweled | lädt knapp zwei Minuten, hält seine Einstellungen für beschädigt, dann das Spielfeld mit der Anleitung, 1 bis 2 Bilder |
| Super Collapse! 2 | nach gut einer Minute die Auswahl der Spielarten, dann die des Levels; weiter nicht probiert. Kleine Schrift ist zerfranst |
| Ricochet Lost Worlds | Ladebild, nach vier Minuten nicht fertig; die PC-Version kommt ins Menü |
| Dangerous Mines, Hardwood Solitaire | Ladebild, der Balken bleibt bei einem Drittel bis einem Viertel stehen |
| Zuma | endet beim Start mit einer C++-Ausnahme |

Die Spiele sind die Testversionen der Disc von Xbox Live Arcade. Große Spiele sind nicht probiert und werden nicht passen.

## Was fehlt

- Tempo: Der SH-4 ist vielfach langsamer als der Pentium III. Braucht ein Bild länger als 50 ms, geht die Uhr des Programms langsamer: Zeitlupe statt
  ausgelassener Bilder. Jeder Zugriff auf einen Chip kostet eine Ausnahme der MMU.
- Ausnahmen in Windows-Art (Zuma), Zeichnen in Texturen, ein Teil der Register-Combiner, Ecken über 22 500 je Bild.
- Netzwerk, Xbox Live, Filme, Programme mit eigenen Programmen für den Ton-DSP.

## Bauen und testen

```sh
source $KOS_BASE/environ.sh
make -C xbox creator                     # das Programm für den Creator
make -C xbox STATS=1 KEYS="500:start"    # mit Messwerten und gedrückten Tasten
make -C xbox/host && build/xbox/host SPIEL.xiso -t 9 -s 8500 -o BILDER    # Version für den PC
make -C xbox/tests jit && qemu-sh4 build/xbox/jit-sh4 6000               # Übersetzer gegen Interpreter, mit zufälligem Code
```

Zufallstest des Übersetzers: ganze Zahlen, MMX, die nativen Schleifen und x87 mit floats ohne Abweichung, solange keine SSE-Register beteiligt sind. Bei
SSE bleiben zwei bis drei auf tausend Stücke, bei x87 mit beliebigen Zahlen selten eins. Die angesehenen kamen von Zahlen nahe null (Denormale), die der SH-4 als 0 rechnet, und bei SSE vom Runden; nicht jede ist untersucht. Von 80 000
zufälligen Vertex-Programmen weichen 98 ab, alle nach einer Teilung durch 0.

(c) 2026 Pascal Papara. GPL v3 oder neuer.
