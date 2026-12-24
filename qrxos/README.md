# QRX OS One für Dreamcast

Der Desktop von QRX OS One, nativ auf dem SH-4 der Sega Dreamcast: Fenster, Taskleiste,
Startmenü, Dateifenster und Terminal, dazu Programme für AROS, AmigaOS 3.x, Windows und Linux.

![Startmenü, Solitär (Windows), HippoPlayer (Amiga) und eine AROS-Demo](docs/screens.jpg)

**Stand:** geprüft im Emulator Flycast. Auf echter Hardware noch nicht getestet.

## Was läuft

| Bereich | Umsetzung |
|---|---|
| Kern | KallistiOS, darauf eigener Fenstermanager auf der PowerVR2, nachladbare SH-4-Programme |
| AROS | AROS-API (exec, dos, intuition, graphics, gadtools, layers, diskfont …) mit den originalen Strukturen; Programme werden aus ihrem Quelltext mit `sdk/qrx-cc` gebaut |
| AmigaOS 3.x | 68k-Interpreter und HLE-Bibliotheken aus QRX OS One (`QRXOS3`), Ton über Paula-Nachbildung |
| Windows | x86-Interpreter und Win32-HLE aus QRX OS One (`qrx-win32`) mit GDI, DirectDraw, DirectSound, waveOut, Threads, Kindprozessen |
| Linux | i386-Programme über Systemaufruf-HLE (`qrx-i386`), einfache X11-Programme |
| 3D | `qgl`: Dreiecke, Texturen und Tiefenpuffer der PowerVR2 im Fenster (Cube 3D: 50 Bilder/s) |
| Eingabe | Maus, Tastatur (mehrere Belegungen), Controller (Stick = Zeiger, A/B = Tasten, Start = Menü) |
| Netz | Modem mit PPP, Breitband- und LAN-Adapter mit DHCP; `ping` und `wget` (HTTP ohne TLS) |
| Ton | gemischte Stimmen auf dem AICA, WAV-Wiedergabe |

MorphOS und AmigaOS 4 sind bewusst nicht enthalten.

## Grenzen

- **AROS SH-4:** AROS gibt es offiziell nicht für den SH-4, also auch keine fertigen Programme.
  Dieser Port ist quelltextkompatibel und hat ein eigenes Programmformat (ELF).
- **Speicher:** 16 MB insgesamt. Nach dem Start sind gut 14 MB frei, die Windows-Laufzeit belegt davon einige; größere Programme passen nicht hinein.
- **Tempo:** Die Interpreter schaffen rund 1,5 Millionen Befehle je Sekunde. Das reicht für
  Büroprogramme, Karten- und Brettspiele, Konsolenprogramme und Musik, nicht für Actionspiele.
- **Amiga:** Programme, die das System benutzen. Kein Copper- oder Blitter-Bild (also keine
  Spiele und Demos, die direkt auf die Chips zugreifen), kein MUI, BOOPSI oder ReAction und
  keine AROS-68k-Programme mit `crt.library`.
- **Windows:** keine Datei- und Druckdialoge, kein Winsock, kein Direct3D auf der PowerVR2.
- **Ungetestet:** echte Konsole, SD-Karte, Breitband- und LAN-Adapter.

## Bauen

Nötig sind KallistiOS mit SH-4-Compiler (`../scripts/setup-toolchain.sh`), ein Checkout von
QRX OS One (die Laufzeiten, Schriften und freien Programme kommen von dort und liegen nicht in
diesem Repository), außerdem `genisoimage`, `unzip`, `xz`, `dpkg-deb`, Python mit NumPy und Pillow und
ein GCC mit `-m32`.

```sh
source $KOS_BASE/environ.sh
cd qrxos
make -j4 disc QRXOSONE=/pfad/zu/qrxosone
```

Das Ergebnis `../dist/qrxos/disc/disc.gdi` läuft in Emulatoren und mit GDEMU. Ein CDI-Abbild
für CD-R erzeugt der Build nicht.

Eigene Dateien kommen vor dem Bauen nach `../dist/qrxos/sys` (das ist `SYS:`), Windows-Programme
etwa nach `sys/Windows`. Eine Datei `Startup` neben `1ST_READ.BIN` enthält Befehle für den Start.

## Eigene Programme

```sh
sdk/qrx-cc -o MeinProgramm main.c      # AROS-API, C-Bibliothek, qrx/qrx.h und qrx/qgl.h
```

Beispiele: `apps/cube3d.c`, `apps/paint.c`, `apps/aros/`.

## Bedienen

Ein Doppelklick startet Programme aller vier Welten; das passende Laufzeitprogramm wird am
Dateiformat erkannt. `.wav` und `.mod` werden abgespielt. Im Terminal zeigt `help` die Befehle,
`dial` wählt sich ein (Nummer, Name und Kennwort: Einstellungen, Network). „Save“ in den
Einstellungen sichert sie auf der VMU.

## Tests

```sh
# schnelle Pfade der Interpreter gegen den vollständigen Kern, mit Zufallsbefehlen (auf dem PC)
cc -O2 -w -D__thread= -I../build/qrxos/rt/os3 -o f68 tests/fast68_test.c -lm && ./f68 1000000
# tests/fast86_test.c: ebenso, zusätzlich mit den Dateien aus build/qrxos/rt/qmath
# ganzes System in Flycast steuern, mit Bildschirmfotos
tools/emu.py ../dist/qrxos/disc/disc.gdi out "until:is up" wait:2 dclick:40,400 shot:amiga
```

`tools/emu.py` erwartet für Mausziele die Zeile `debug` in der Datei `Startup`.

## Lizenzen

Der Code hier steht unter der Lizenz dieses Repositorys. `c/aros`, `apps/aros` und die
AROS-Header stehen unter der AROS Public License (`LICENSE` in den Verzeichnissen). Auf den
Datenträger kommen außerdem Programme aus ReactOS (GPL), busybox (GPL), AROS-68k-Befehle (APL)
und HippoPlayer (MIT). Wer ein fertiges Abbild weitergibt, muss deren Lizenzen einhalten.
