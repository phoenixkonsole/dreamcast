# Xbox auf der Dreamcast

Ein Emulator für die erste Xbox, als Programm für die Dreamcast. **Ein Experiment am Anfang**: Kleine Homebrew läuft, ein Arcade-Spiel
kommt bis ins laufende Spiel (mit 1 bis 2 Bildern in der Sekunde), andere bis zu Menü oder Ladebild. Getestet ist alles nur im Emulator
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
niemand braucht, wird gepackt. Was sich nicht packen lässt, wandert in den Grafikspeicher, solange dort 2 MB für Texturen frei bleiben.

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

In Flycast, am 1.1.2027. „Bilder“ sind die gezeigten je Sekunde.

| Programm | Ergebnis |
|---|---|
| nxdk-Beispiel hello, xaudio | läuft; der Ton ist nicht mit den Ohren geprüft |
| nxdk-Beispiel triangle | läuft, 20 Bilder |
| nxdk-Beispiel SDL2 | läuft, 12 Bilder |
| nxdk-Beispiel mesh | läuft, 5 Bilder |
| Mutant Storm | Logo und Menü mit 20 bis 60 Bildern; nach rund 40 Sekunden Laden im ersten Raum, dort 1 bis 2 Bilder |
| Bankshot Billiards | Menüs mit 2 bis 3 Bildern, dann der Tisch mit einem Bild alle 3 bis 4 Sekunden; ein Teil der Kugeln fehlt |
| Bejeweled | Titel, der Ladebalken kriecht; nach drei Minuten nicht fertig |
| Ricochet Lost Worlds, Super Collapse! 2 | Ladebild; nach drei Minuten nicht fertig |
| Dangerous Mines, Hardwood Solitaire | Ladebild, der Balken bleibt bei einem Drittel bis einem Viertel stehen |
| Zuma | endet beim Start mit einer C++-Ausnahme |

Die Spiele sind die Testversionen der Disc von Xbox Live Arcade. Große Spiele sind nicht probiert und werden nicht passen.

## Was fehlt

- Tempo: Vertex-Programme werden interpretiert, und jeder Zugriff auf einen Chip kostet eine Ausnahme der MMU.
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

Zufallstest des Übersetzers: ganze Zahlen und MMX ohne Abweichung. Bei x87 und SSE bleiben einige auf tausend Stücke. Die angesehenen kamen von
Zahlen nahe null (Denormale), die der SH-4 als 0 rechnet; nicht jede ist untersucht.

(c) 2026 Pascal Papara. GPL v3 oder neuer.
