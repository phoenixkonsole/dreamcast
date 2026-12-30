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
| AmigaOS 3.x | 68k-JIT (`runtimes/jit68.h`) und HLE-Bibliotheken aus QRX OS One (`QRXOS3`) mit MUI (Zune), ReAction, BOOPSI, bsdsocket und Paula-Nachbildung |
| Windows | x86-JIT (`runtimes/jit86.h`) und Win32-HLE aus QRX OS One (`qrx-win32`) mit GDI, DirectDraw, DirectSound, waveOut, MIDI, Threads, Kindprozessen |
| Linux | i386-Programme (derselbe JIT) über Systemaufruf-HLE (`qrx-i386`), einfache X11-Programme |
| 3D | `qgl`: Dreiecke, Texturen und Tiefenpuffer der PowerVR2 im Fenster (Cube 3D: 50 Bilder/s); Direct3D, OpenGL und Glide für Windows-Programme |
| Eingabe | Maus, Tastatur (mehrere Belegungen); alles geht auch nur mit dem Controller, an jedem Anschluss (siehe „Controller“) |
| Netz | Modem mit PPP, Breitband- und LAN-Adapter mit DHCP; `ping` und `wget` (HTTP ohne TLS) |
| Ton | gemischte Stimmen auf dem AICA, WAV-Wiedergabe; General MIDI auf 24 Stimmen des Soundchips (`kernel/midi.c`) |

MorphOS und AmigaOS 4 sind bewusst nicht enthalten.

## Controller

Alles lässt sich ohne Maus und Tastatur bedienen; der Controller darf in jedem Anschluss stecken, mehrere gelten zusammen
als einer. Im Startmenü zeigt „Controls“ die Belegung, in einem Spiel „What the buttons do“ die des Spiels.

| Taste | Oberfläche | Spiel |
|---|---|---|
| Stick | Zeiger (größer als mit der Maus) | Pfeiltasten |
| Steuerkreuz | in Menüs und Dateilisten von Eintrag zu Eintrag, sonst Zeiger | Pfeiltasten |
| A | Klick, Öffnen | je nach Spiel, meist Schießen oder Gas, in Menüs Bestätigen |
| B | rechte Maustaste, zurück | je nach Spiel |
| X | Übersicht aller Fenster | je nach Spiel |
| Y | Bildschirmtastatur | je nach Spiel |
| L, R | Blättern | je nach Spiel |
| Start | Startmenü | Esc oder Enter |
| **Start gehalten** (0,7 s) | Menü des Programms | dasselbe Menü über dem Spiel |

Das Menü zum gehaltenen Start: weiter, Spieltasten oder Zeiger, Bildschirmtastatur, Belegung, zur Oberfläche, Programm beenden.
Eigene Belegungen gibt es für Doom, Quake, Daytona USA, Sega Rally und Tomb Raider II (`games[]` in `kernel/pad.c`),
andere Vollbildprogramme bekommen eine allgemeine. In Sega Rally bestätigt Start, A (Gas) geht in den Menüs zurück. Die Spiele sehen dabei eine Tastatur, keinen Joystick.

## Grenzen

- **AROS SH-4:** AROS gibt es offiziell nicht für den SH-4, also auch keine fertigen Programme.
  Dieser Port ist quelltextkompatibel und hat ein eigenes Programmformat (ELF).
- **Speicher:** 16 MB insgesamt (32 MB auf umgebauten Konsolen werden erkannt, nur im Emulator geprüft), auf dem Desktop sind gut 14 MB frei. Die Windows-Laufzeit belegt davon
  2 bis 3 MB. Wird es eng, nutzt sie unbelegten Texturspeicher der PowerVR2 für das Programm
  mit. Reicht auch das nicht, packt sie Seiten, die das Programm länger nicht benutzt hat; was sich
  nicht packen lässt, wandert in den Texturspeicher. So
  laufen Daytona USA, Sega Rally und Road Rash; große Spiele wie Need for Speed II SE brauchen trotzdem 32 MB. Amiga-Programme
  bekommen je nach Größe 2, 4 oder 8 MB, mehr mit `QRXOS3 --mem MB programm`.
- **Tempo:** Der JIT übersetzt x86 und 68k in SH-4-Code und ist in Rechenschleifen rund 39-mal (x86)
  und 11-mal (68k) so schnell wie der Interpreter. Gleitkomma läuft über Hilfsroutinen.
  Doom 95 läuft mit Ton in 640 × 400 mit 24 bis 36 Bildern/s, einfache 2D-Spiele mit etwa 30,
  WinQuake nur mit 1 bis 2 (Emulator Flycast; Einzelheiten: [docs/kompatibilitaet.md](docs/kompatibilitaet.md)).
- **Amiga:** Programme, die das System benutzen. Kein Copper- oder Blitter-Bild, also keine
  Spiele und Demos, die direkt auf die Chips zugreifen. Kein TLS (AmiSSL), keine Datatypes aus
  fremden Klassen, keine mitgebrachten Bitmap-Schriften.
- **Windows:** keine Datei- und Druckdialoge, kein Winsock.
- **3D für Windows-Programme:** Direct3D (ohne einige Teile von Version 7), OpenGL 1.1 und Glide 2 zeichnen über die PowerVR2, siehe
  `docs/kompatibilitaet.md`. Der Speicher von 16 MB ist die Grenze: Spiele, die selbst 16 MB oder mehr verlangen, laufen meist nicht.
- **Ungetestet:** echte Konsole (auch der JIT und der Texturspeicher als Programmspeicher), SD-Karte, Breitband- und LAN-Adapter.

## Bauen

Nötig sind KallistiOS mit SH-4-Compiler (`../scripts/setup-toolchain.sh`), ein Checkout von
QRX OS One (die Laufzeiten, Schriften und freien Programme kommen von dort und liegen nicht in
diesem Repository), außerdem `genisoimage`, `unzip`, `xz`, `dpkg-deb`, Python mit NumPy und Pillow und
ein GCC mit `-m32`. Der Quelltext von MUI (Zune für 68k, APL) liegt in `third_party/zune68`.

```sh
source $KOS_BASE/environ.sh
cd qrxos
make -j4 disc QRXOSONE=/pfad/zu/qrxosone
```

Das Ergebnis `../dist/qrxos/disc/disc.gdi` läuft in Emulatoren und mit GDEMU. Ein CDI-Abbild
für CD-R erzeugt der Build nicht.

Eigene Dateien kommen vor dem Bauen nach `../dist/qrxos/sys` (das ist `SYS:`), Windows-Programme
etwa nach `sys/Windows`. Eine Datei `Startup` neben `1ST_READ.BIN` enthält Befehle für den Start.

Ohne Bauen geht es mit dem Image Creator (`../tools/gdicreator`): „QRX-OS-One-Disc erstellen …“ macht
GDI und CDI und legt eigene Programme nach `SYS:Windows`, `SYS:Amiga` und `SYS:Linux`:

```sh
python ../tools/gdicreator/gdicreator.py --qrx ZIEL --windows doom95.zip --amiga iGame.lha
```

`tools/creator.sh` übernimmt nach `make disc` den neuen Stand in den Creator.

## Eigene Programme

```sh
sdk/qrx-cc -o MeinProgramm main.c      # AROS-API, C-Bibliothek, qrx/qrx.h und qrx/qgl.h
```

Beispiele: `apps/cube3d.c`, `apps/paint.c`, `apps/aros/`.

## Kompatibilität

Geprüfte Windows-Demos und die Amiga-Programme der Seiten 1 bis 6 von amiga-news.de, je mit
Bildschirmfoto: [docs/kompatibilitaet.md](docs/kompatibilitaet.md).

## Bedienen

Ein Doppelklick startet Programme aller vier Welten; das passende Laufzeitprogramm wird am
Dateiformat erkannt. `.wav`, `.mid` und `.mod` werden abgespielt. Im Terminal zeigt `help` die Befehle,
`dial` wählt sich ein (Nummer, Name und Kennwort: Einstellungen, Network). „Save“ in den
Einstellungen sichert sie auf der VMU.

## Tests

```sh
# schnelle Pfade der Interpreter gegen den vollständigen Kern, mit Zufallsbefehlen (auf dem PC)
cc -O2 -w -D__thread= -I../build/qrxos/rt/os3 -o f68 tests/fast68_test.c -lm && ./f68 1000000
# tests/fast86_test.c: ebenso, zusätzlich mit den Dateien aus build/qrxos/rt/qmath
# tests/jit86_test.c, tests/jit68_test.c: die JITs gegen den Kern, mit sh4-linux-gnu-gcc und qemu-sh4 (Befehle im Kopf)
# mit tests/strict.c gebunden halten sie an Zugriffen an, die nicht ausgerichtet sind (die Dreamcast tut das, Flycast nicht)
# make disc ALIGN=1: dasselbe für den übersetzten C-Code: eigene Disc in ../dist/qrxos-align, meldet [ALIGN] (kernel/align.c)
# ganzes System in Flycast steuern, mit Bildschirmfotos
tools/emu.py ../dist/qrxos/disc/disc.gdi out "until:is up" wait:2 dclick:40,400 shot:amiga
```

`tools/emu.py` erwartet für Mausziele die Zeile `debug` in der Datei `Startup`.

## Lizenzen

Der Code hier steht unter der Lizenz dieses Repositorys. `c/aros`, `apps/aros` und die
AROS-Header stehen unter der AROS Public License (`LICENSE` in den Verzeichnissen). Auf den
Datenträger kommen außerdem Programme aus ReactOS (GPL), busybox (GPL), AROS-68k-Befehle und Zune (APL)
und HippoPlayer (MIT). Wer ein fertiges Abbild weitergibt, muss deren Lizenzen einhalten.
