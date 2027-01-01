# PC Engine CD auf der Dreamcast

Ein Emulator für CDs und HuCards der PC Engine (TurboGrafx-16). Er braucht **kein BIOS und keine System Card**: Was die Spiele
davon erwarten, ist neu geschrieben. Aus deinen Images macht der [Creator](../tools/gdicreator/README.md#pc-engine-cd-1) eine
Dreamcast-Disc. Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py SPIEL.cue --pcecd ZIEL --gdi      # ein Spiel, die Disc startet es sofort
python tools/gdicreator/gdicreator.py ORDNER --pcecd ZIEL --cdi         # alle CDs und HuCards des Ordners, mit Liste
python tools/gdicreator/gdicreator.py --pcecd ZIEL --cdi                # ohne Spiel, für echte CDs der PC Engine
```

| Lesbar | |
|---|---|
| CDs | CUE mit BIN oder WAV, CCD mit IMG, einzelne ISO-, BIN- oder IMG-Dateien. Musik der CD bleibt Musik der Disc |
| HuCards | `.pce`, auch in `.zip`, mit oder ohne Vorspann von 512 Byte |
| SuperGrafx | `.sgx`, oder CD und HuCard mit „SGX“ oder „SuperGrafx“ im Dateinamen |

Nachgebaut sind CD-ROM², Super CD-ROM², Arcade Card, SuperGrafx, die Karten mit eigener Speicherumschaltung (Street Fighter II, Populous) und die
Controller mit zwei und sechs Tasten, bis zu vier davon.

## CD-Wechsel

- **CDs auf derselben Disc:** im Menü unter „CD im Laufwerk“ mit links und rechts. Das Spiel läuft danach mit der anderen CD weiter,
  so wie es Spiele auf zwei CDs verlangen.
- **Echte CDs:** Deckel auf, CD hinein, Deckel zu, im laufenden Spiel oder im Menü unter „Andere Disc einlegen“. Ob das Laufwerk einer
  echten Dreamcast CDs der PC Engine so liest, ist **nicht geprüft**. Im Emulator lässt sich nur der Ablauf testen.

## Bedienung

| Dreamcast | Zwei Tasten (Vorgabe) | getauscht | Sechs Tasten |
|---|---|---|---|
| A | I | II | III |
| B | II | I | II |
| X | II | Turbo II | IV |
| Y | Turbo I | Turbo I | V |
| L | Select | Select | VI |
| R | Run | Run | I |

Start ist Run, L + Start ist in jeder Belegung Select. Eine vierte Belegung stellst du im Menü selbst zusammen.

| Tasten | Funktion |
|---|---|
| L + R + Start | Menü |
| L + R + X | Stand speichern |
| L + R + Y | Stand laden |

Im Menü: drei Plätze für Spielstände, Tasten, Bild scharf, weich, mit Bildzeilen oder beidem, Bildgröße, CD-Wechsel, anderes Spiel, Neustart,
andere Disc. Texte auf Deutsch oder Englisch, je nach Sprache der Konsole.

**Spielstände** gehen an jeder Stelle. Sie liegen im Speicher der Konsole, auf einer VMU oder auf einer SD-Karte am seriellen Anschluss. In den
Tests hatten sie 21 bis 71 KB. Was die Spiele selbst im Speicher des CD-Laufwerks sichern, landet immer auf der VMU, auch bei HuCards.

## Technik

| Teil | Lösung |
|---|---|
| HuC6280 | Recompiler nach SH-4 (`sys/jit.c`): Blöcke bis zum nächsten Sprung, direkt aneinandergehängt. Er rechnet auf den Takt genau wie der Interpreter (`sys/cpu.c`), der Seltenes übernimmt. Wartet ein Programm in einer Schleife, kostet es keine Zeit |
| Bild | Zeile für Zeile wie im Original (`sys/video.c`), mit Prioritäten, 16 Sprites je Zeile, wechselnden Auflösungen und den zwei Ebenen des SuperGrafx. Kacheln liegen fertig umgewandelt bereit. Der PowerVR vergrößert das Ergebnis |
| Ton | sechs Stimmen, Rauschen, LFO und ADPCM (`sys/psg.c`), Musik der CD spielt das Laufwerk |
| CD | die Schnittstelle des Laufwerks (`sys/cdu.c`), ein eigener Thread liest voraus (`sys/dcdisc.c`) |
| System Card | neu geschrieben (`sys/bios.c`, `sys/psgbios.c`): Laden, ADPCM, Musik, Rechnen, Schrift. Ihre eingebauten Wellenformen und Hüllkurven sind eigene, Spiele mit Musik daraus können anders klingen als im Original |

Reicht die Zeit nicht, bleiben erst Bilder weg, bevor das Spiel langsamer wird.

## Stand

Alles wurde **nur im Emulator Flycast** gemessen, nicht auf einer echten Dreamcast. Flycast bildet den Cache des SH-4 nicht nach, eine echte
Konsole ist also vermutlich langsamer. **Ein Kaufspiel war nicht dabei**, nur Homebrew, Demos und Testprogramme, deren Autoren sie frei anbieten.
Ob ein bestimmtes Kaufspiel läuft, ist damit offen.

Gemessen sind **170 Programme**: 137 HuCards und 33 CDs, je neun Sekunden mit gedrückten Tasten. Varianten zusammengefasst sind das
**109 verschiedene Titel**: 9 kleine Spiele, 11 spielbare Proben, 39 Demos und 50 Testprogramme, Werkzeuge und Lehrstücke. Hundert richtige Spiele, die
man frei benutzen darf, waren für die PC Engine nicht zu finden.

| Ergebnis in Flycast | Programme |
|---|---:|
| volles Tempo und jedes Bild gezeigt | 148 |
| volles Tempo, einzelne Bilder fehlen (unter 5 %) | 5 |
| volles Tempo, mehr Bilder fehlen | 15 |
| langsamer als das Original | 2 |

Die zwei langsamen sind keine HuCards, sondern Speicherteile einer Demo, die allein nur abstürzen. Die übrigen mit fehlenden Bildern sind fast alle
Werkzeuge, die ununterbrochen Tasten oder Takte zählen. Bei Spielen und Demos trifft es „Kannagi library demo“, „Gunstar logo“ und die Axelay-Demo für das SuperGrafx.

| Titel | von | Art | Bilder von 540 | Rechenzeit |
|---|---|---|---:|---:|
| 3D space shooter | yhzmr442 (Gorimuchu) | Spiel | 540 | 93 % |
| 3D tank game | yhzmr442 (Gorimuchu) | Spiel | 540 | 74 % |
| Beer Girl Stadium (2 Fassungen) | bjorn-nah | Spiel | 540 | 51 % |
| HuZERO Caravan Edition | Chris Covell | Spiel | 540 | 73 % |
| Pong, the Hu-Go! game (2 Fassungen) | Zeograd, Pit | Spiel | 540 | 52 % |
| Tales of the Unemployed (2 Fassungen) | bjorn-nah | Spiel | 540 | 54 % |
| Timefend | bjorn-nah | Spiel | 540 | 50 % |
| Tongueman's Logic (3 Fassungen) | Chris Covell | Spiel | 515 | 81 % |
| WIW: Alice | bjorn-nah | Spiel | 540 | 52 % |
| Alddee | HuC samples | Spielprobe | 540 | 53 % |
| Fast runner | unbekannt | Spielprobe | 540 | 39 % |
| HuC Scroll | HuC | Spielprobe | 540 | 42 % |
| HuC shmup (2 Fassungen) | John Brandwood / HuC | Spielprobe | 540 | 50 % |
| HucNoid | HuC samples | Spielprobe | 540 | 48 % |
| Kannagi action demo | Kannagi | Spielprobe | 540 | 59 % |
| Kannagi library demo | Kannagi | Spielprobe | 390 | 100 % |
| Metatile map | John Brandwood / HuC | Spielprobe | 540 | 44 % |
| RPG battle | HuC samples | Spielprobe | 540 | 45 % |
| Sprite walk | MrRafael-dev | Spielprobe | 540 | 80 % |
| Walker | langel dev kit | Spielprobe | 540 | 39 % |
| 3D ship | yhzmr442 (Gorimuchu) | Demo | 540 | 79 % |
| 64 sprites | kenta888 | Demo | 540 | 59 % |
| And Now… The News! | Up Rough | Demo | 540 | 55 % |
| Axelay demo parts (4 Fassungen) | Chris Covell | Demo | 540 | 65 % |
| Axelay SuperGrafx demo (2 Fassungen) | Chris Covell | Demo | 372 | 87 % |
| Bar Frog Tux | Dekadence | Demo | 540 | 64 % |
| Binary Star | Chris Covell | Demo | 540 | 46 % |
| Captain Cavern … | Up Rough | Demo | 540 | 87 % |
| CMC Courage diskmag (2 Fassungen) | Chris Covell | Demo | 540 | 47 % |
| Fade In | soiaf | Demo | 540 | 35 % |
| Fast CD streaming | John Brandwood / HuC | Demo | 540 | 47 % |
| Fractal Engine (2 Fassungen) | Chris Covell | Demo | 540 | 82 % |
| Fractal Engine 2 (2 Fassungen) | Chris Covell | Demo | 540 | 67 % |
| Game of Life | langel dev kit | Demo | 540 | 35 % |
| Going Back to the Roots (2 Fassungen) | djax / HS | Demo | 540 | 43 % |
| Greyscale Test | Chris Covell | Demo | 540 | 45 % |
| Gunstar logo | Chris Covell | Demo | 368 | 100 % |
| Hi-Res Slideshow | Chris Covell | Demo | 540 | 58 % |
| Hidden Pics | Chris Covell | Demo | 540 | 41 % |
| Infoticaires 2014 | Obsolete Tears | Demo | 540 | 50 % |
| Le petit chat n'est pas mort | Punkfloyd | Demo | 540 | 92 % |
| Old Is Beautiful | Chris Covell | Demo | 540 | 50 % |
| Parallax | Eagzaro | Demo | 540 | 76 % |
| Shipping is a Feature | Punkfloyd | Demo | 540 | 39 % |
| SID Player | Chris Covell | Demo | 540 | 39 % |
| Slideshow | langel dev kit | Demo | 540 | 46 % |
| Splash Screen | soiaf | Demo | 540 | 35 % |
| SplitRes (2 Fassungen) | Chris Covell | Demo | 540 | 86 % |
| Starwave (2 Fassungen) | Magic Team | Demo | 540 | 68 % |
| UP-14: Datastorm 2014 (3 Fassungen) | Up Rough / Tulou | Demo | 538 | 52 % |
| UP-17: Datastorm 2017 | Up Rough | Demo | 540 | 52 % |
| UP-18: Datastorm 2018 | Up Rough / Tulou | Demo | 540 | 61 % |
| UP-19: Datastorm 2019 | Up Rough | Demo | 540 | 74 % |
| Wavy: Big | Chris Covell | Demo | 540 | 58 % |
| Wavy: Diver | Chris Covell | Demo | 540 | 65 % |
| Wavy: Flag | Chris Covell | Demo | 540 | 67 % |
| Wavy: Orca | Chris Covell | Demo | 540 | 65 % |
| Wavy: Seal | Chris Covell | Demo | 540 | 65 % |
| Wavy: Sky | Chris Covell | Demo | 540 | 65 % |
| 480i picture | unbekannt | Test, Werkzeug, Lehrstück | 540 | 82 % |
| 512 Colours | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 66 % |
| ADPCM Test | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 44 % |
| Arcade Card test | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 34 % |
| Background 128x64 | rgalland | Test, Werkzeug, Lehrstück | 540 | 36 % |
| Background 64x32 | rgalland | Test, Werkzeug, Lehrstück | 540 | 38 % |
| Ball | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 38 % |
| Big sprites | kenta888 | Test, Werkzeug, Lehrstück | 540 | 46 % |
| BRAM Tool (2 Fassungen) | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 62 % |
| CD error screen | nicolebranagan | Test, Werkzeug, Lehrstück | 540 | 47 % |
| Core start samples (6 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 47 % |
| CPU Test | Chris Covell | Test, Werkzeug, Lehrstück | 242 | 100 % |
| DefleMask player | soiaf | Test, Werkzeug, Lehrstück | 540 | 81 % |
| Huffman test | Vectrex28 | Test, Werkzeug, Lehrstück | 173 | 100 % |
| HuSIC | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 49 % |
| HuSIC sound sample (8 Fassungen) | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 50 % |
| HuXM player | Turboxray | Test, Werkzeug, Lehrstück | 540 | 72 % |
| HuXM: Fletch | Turboxray | Test, Werkzeug, Lehrstück | 540 | 68 % |
| HuXM: Night Train | Turboxray | Test, Werkzeug, Lehrstück | 540 | 68 % |
| Latching Test | rgalland | Test, Werkzeug, Lehrstück | 540 | 36 % |
| Loading Screen | rgalland | Test, Werkzeug, Lehrstück | 540 | 33 % |
| MML music (2 Fassungen) | dev kit samples | Test, Werkzeug, Lehrstück | 540 | 35 % |
| Mouse Test (2 Fassungen) | Dave Shadoff | Test, Werkzeug, Lehrstück | 540 | 43 % |
| News: parts for the memory (2 Fassungen) | Up Rough | Test, Werkzeug, Lehrstück | 143 | 227 % |
| Overlay sample (2 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 47 % |
| Pad Test | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 41 % |
| PC Engine Boilerplate | InkboxSoftware | Test, Werkzeug, Lehrstück | 540 | 34 % |
| PCEAS 2 test | Tomaitheous | Test, Werkzeug, Lehrstück | 540 | 11 % |
| PCEAS tutorial (2 Fassungen) | Tomaitheous | Test, Werkzeug, Lehrstück | 540 | 66 % |
| PCEmon (20 Fassungen) | Chris Covell / Dave Shadoff | Test, Werkzeug, Lehrstück | 375 | 100 % |
| PCM playback (2 Fassungen) | soiaf | Test, Werkzeug, Lehrstück | 540 | 33 % |
| PCMgine Waveform Tool | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 42 % |
| Screen Dimension Test (2 Fassungen) | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 43 % |
| SCSI Test | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 65 % |
| Seek Test 2 | pce-devel | Test, Werkzeug, Lehrstück | 540 | 42 % |
| Sound samples (2 Fassungen) | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 36 % |
| Sprite | rgalland | Test, Werkzeug, Lehrstück | 540 | 35 % |
| Squirrel (2 Fassungen) | Aetherbyte | Test, Werkzeug, Lehrstück | 540 | 62 % |
| Squirrel sample | soiaf | Test, Werkzeug, Lehrstück | 540 | 37 % |
| SuperGrafx scroll | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 76 % |
| SuperGrafx test (2 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 82 % |
| System Card hello (2 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 38 % |
| Tutorial 1 | soiaf | Test, Werkzeug, Lehrstück | 540 | 20 % |
| Tutorial 2 | soiaf | Test, Werkzeug, Lehrstück | 540 | 20 % |
| Tutorial 3 | soiaf | Test, Werkzeug, Lehrstück | 540 | 40 % |
| Tutorial 4 | soiaf | Test, Werkzeug, Lehrstück | 540 | 32 % |
| Tutorial 5 | soiaf | Test, Werkzeug, Lehrstück | 540 | 58 % |
| Tutorial 6 | soiaf | Test, Werkzeug, Lehrstück | 540 | 33 % |
| Tutorial 7 | soiaf | Test, Werkzeug, Lehrstück | 540 | 37 % |
| View Area | soiaf | Test, Werkzeug, Lehrstück | 540 | 34 % |

Bei mehreren Fassungen zählt die schlechteste. Rechenzeit: Anteil einer Sekunde, den der Emulator im Mittel braucht; bei 100 % lässt er Bilder weg.

## Bauen und Testen

```sh
make -C pcecd                        # build/pcecd/pcecd.elf, braucht KallistiOS
make -C pcecd creator                # dasselbe für den Creator, nach jeder Änderung
make -C pcecd/tests                  # dieselbe Maschine für den PC, ohne Bild: host
make -C pcecd NAME=-t TEST_JIT=400   # 400 Zufallsprogramme: Recompiler gegen Interpreter
```

`STATS=1` schreibt jede Sekunde, was sie gekostet hat, auf die serielle Schnittstelle. `AUTO=600` startet alle Spiele der Disc nacheinander und
schreibt für jedes eine Zeile. `KEYS` und `MENU` drücken Tasten, `PROFILE=n` zeigt mit `tests/profile.py`, wo die Zeit bleibt.
`tests/music.py` macht eine CD mit Tönen bekannter Höhe.

| Prüfung | Ergebnis |
|---|---|
| Recompiler gegen Interpreter | über 4000 Zufallsprogramme, keine Abweichung durch den Recompiler |
| Spielstand speichern und laden (PC) | alle 170 Programme laufen danach gleich weiter |
| CD mit Tönen | Musik läuft in Schleife, Tonhöhe stimmt, keine Aussetzer |
| Menü, CD-Wechsel, Spielstand auf der VMU, GDI und CDI | in Flycast ausprobiert |
| Arcade Card | **nicht bestätigt**, das einzige Testprogramm verlangt zugleich ein SuperGrafx und hielt an |
| Spielstand auf SD-Karte, Deckel öffnen, echte CDs | **nicht geprüft** |

Lizenz: GPL v3 oder neuer, `tools/gdicreator/resources/pcecd/LICENCE.TXT`. Die Schriften Shinonome und font8x8 sind gemeinfrei.
Portierung und Emulator: Pascal Papara.
