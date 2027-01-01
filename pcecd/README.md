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
| Bild | Zeile für Zeile wie im Original (`sys/video.c`), mit Prioritäten, 16 Sprites je Zeile, wechselnden Auflösungen und den zwei Ebenen des SuperGrafx. Kacheln liegen fertig umgewandelt bereit. Sprites werden mit Bitmasken gleich an ihren Platz gemalt. Der PowerVR vergrößert das Ergebnis |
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
| volles Tempo und jedes Bild gezeigt | 166 |
| volles Tempo, aber Bilder fehlen | 2 |
| langsamer als das Original | 2 |

Die zwei langsamen sind keine HuCards, sondern Speicherteile einer Demo, die allein nur abstürzen. Die zwei mit fehlenden Bildern
sind Testprogramme: „CPU Test“ und „Huffman test“, die den Prozessor pausenlos beschäftigen. Alle Spiele und Demos zeigen jedes Bild.

| Titel | von | Art | Bilder von 540 | Rechenzeit |
|---|---|---|---:|---:|
| 3D space shooter | yhzmr442 (Gorimuchu) | Spiel | 540 | 76 % |
| 3D tank game | yhzmr442 (Gorimuchu) | Spiel | 540 | 64 % |
| Beer Girl Stadium (2 Fassungen) | bjorn-nah | Spiel | 540 | 44 % |
| HuZERO Caravan Edition | Chris Covell | Spiel | 540 | 64 % |
| Pong, the Hu-Go! game (2 Fassungen) | Zeograd, Pit | Spiel | 540 | 44 % |
| Tales of the Unemployed (2 Fassungen) | bjorn-nah | Spiel | 540 | 47 % |
| Timefend | bjorn-nah | Spiel | 540 | 43 % |
| Tongueman's Logic (3 Fassungen) | Chris Covell | Spiel | 540 | 64 % |
| WIW: Alice | bjorn-nah | Spiel | 540 | 44 % |
| Alddee | HuC samples | Spielprobe | 540 | 44 % |
| Fast runner | unbekannt | Spielprobe | 540 | 34 % |
| HuC Scroll | HuC | Spielprobe | 540 | 34 % |
| HuC shmup (2 Fassungen) | John Brandwood / HuC | Spielprobe | 540 | 43 % |
| HucNoid | HuC samples | Spielprobe | 540 | 41 % |
| Kannagi action demo | Kannagi | Spielprobe | 540 | 47 % |
| Kannagi library demo | Kannagi | Spielprobe | 540 | 100 % |
| Metatile map | John Brandwood / HuC | Spielprobe | 540 | 37 % |
| RPG battle | HuC samples | Spielprobe | 540 | 40 % |
| Sprite walk | MrRafael-dev | Spielprobe | 540 | 76 % |
| Walker | langel dev kit | Spielprobe | 540 | 34 % |
| 3D ship | yhzmr442 (Gorimuchu) | Demo | 540 | 72 % |
| 64 sprites | kenta888 | Demo | 540 | 51 % |
| And Now… The News! | Up Rough | Demo | 540 | 46 % |
| Axelay demo parts (4 Fassungen) | Chris Covell | Demo | 540 | 56 % |
| Axelay SuperGrafx demo (2 Fassungen) | Chris Covell | Demo | 540 | 88 % |
| Bar Frog Tux | Dekadence | Demo | 540 | 55 % |
| Binary Star | Chris Covell | Demo | 540 | 41 % |
| Captain Cavern … | Up Rough | Demo | 540 | 73 % |
| CMC Courage diskmag (2 Fassungen) | Chris Covell | Demo | 540 | 39 % |
| Fade In | soiaf | Demo | 540 | 30 % |
| Fast CD streaming | John Brandwood / HuC | Demo | 540 | 39 % |
| Fractal Engine (2 Fassungen) | Chris Covell | Demo | 540 | 68 % |
| Fractal Engine 2 (2 Fassungen) | Chris Covell | Demo | 540 | 55 % |
| Game of Life | langel dev kit | Demo | 540 | 31 % |
| Going Back to the Roots (2 Fassungen) | djax / HS | Demo | 540 | 39 % |
| Greyscale Test | Chris Covell | Demo | 540 | 37 % |
| Gunstar logo | Chris Covell | Demo | 540 | 89 % |
| Hi-Res Slideshow | Chris Covell | Demo | 540 | 46 % |
| Hidden Pics | Chris Covell | Demo | 540 | 34 % |
| Infoticaires 2014 | Obsolete Tears | Demo | 540 | 44 % |
| Le petit chat n'est pas mort | Punkfloyd | Demo | 540 | 53 % |
| Old Is Beautiful | Chris Covell | Demo | 540 | 46 % |
| Parallax | Eagzaro | Demo | 540 | 67 % |
| Shipping is a Feature | Punkfloyd | Demo | 540 | 34 % |
| SID Player | Chris Covell | Demo | 540 | 35 % |
| Slideshow | langel dev kit | Demo | 540 | 38 % |
| Splash Screen | soiaf | Demo | 540 | 30 % |
| SplitRes (2 Fassungen) | Chris Covell | Demo | 540 | 66 % |
| Starwave (2 Fassungen) | Magic Team | Demo | 540 | 59 % |
| UP-14: Datastorm 2014 (3 Fassungen) | Up Rough / Tulou | Demo | 540 | 46 % |
| UP-17: Datastorm 2017 | Up Rough | Demo | 540 | 47 % |
| UP-18: Datastorm 2018 | Up Rough / Tulou | Demo | 540 | 51 % |
| UP-19: Datastorm 2019 | Up Rough | Demo | 540 | 64 % |
| Wavy: Big | Chris Covell | Demo | 540 | 50 % |
| Wavy: Diver | Chris Covell | Demo | 540 | 57 % |
| Wavy: Flag | Chris Covell | Demo | 540 | 58 % |
| Wavy: Orca | Chris Covell | Demo | 540 | 57 % |
| Wavy: Seal | Chris Covell | Demo | 540 | 57 % |
| Wavy: Sky | Chris Covell | Demo | 540 | 57 % |
| 480i picture | unbekannt | Test, Werkzeug, Lehrstück | 540 | 67 % |
| 512 Colours | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 60 % |
| ADPCM Test | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 37 % |
| Arcade Card test | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 30 % |
| Background 128x64 | rgalland | Test, Werkzeug, Lehrstück | 540 | 31 % |
| Background 64x32 | rgalland | Test, Werkzeug, Lehrstück | 540 | 32 % |
| Ball | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 33 % |
| Big sprites | kenta888 | Test, Werkzeug, Lehrstück | 540 | 40 % |
| BRAM Tool (2 Fassungen) | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 48 % |
| CD error screen | nicolebranagan | Test, Werkzeug, Lehrstück | 540 | 41 % |
| Core start samples (6 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 40 % |
| CPU Test | Chris Covell | Test, Werkzeug, Lehrstück | 315 | 100 % |
| DefleMask player | soiaf | Test, Werkzeug, Lehrstück | 540 | 75 % |
| Huffman test | Vectrex28 | Test, Werkzeug, Lehrstück | 247 | 100 % |
| HuSIC | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 45 % |
| HuSIC sound sample (8 Fassungen) | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 43 % |
| HuXM player | Turboxray | Test, Werkzeug, Lehrstück | 540 | 64 % |
| HuXM: Fletch | Turboxray | Test, Werkzeug, Lehrstück | 540 | 59 % |
| HuXM: Night Train | Turboxray | Test, Werkzeug, Lehrstück | 540 | 59 % |
| Latching Test | rgalland | Test, Werkzeug, Lehrstück | 540 | 34 % |
| Loading Screen | rgalland | Test, Werkzeug, Lehrstück | 540 | 29 % |
| MML music (2 Fassungen) | dev kit samples | Test, Werkzeug, Lehrstück | 540 | 31 % |
| Mouse Test (2 Fassungen) | Dave Shadoff | Test, Werkzeug, Lehrstück | 540 | 39 % |
| News: parts for the memory (2 Fassungen) | Up Rough | Test, Werkzeug, Lehrstück | 146 | 213 % |
| Overlay sample (2 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 42 % |
| Pad Test | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 34 % |
| PC Engine Boilerplate | InkboxSoftware | Test, Werkzeug, Lehrstück | 540 | 30 % |
| PCEAS 2 test | Tomaitheous | Test, Werkzeug, Lehrstück | 540 | 11 % |
| PCEAS tutorial (2 Fassungen) | Tomaitheous | Test, Werkzeug, Lehrstück | 540 | 67 % |
| PCEmon (20 Fassungen) | Chris Covell / Dave Shadoff | Test, Werkzeug, Lehrstück | 540 | 99 % |
| PCM playback (2 Fassungen) | soiaf | Test, Werkzeug, Lehrstück | 540 | 29 % |
| PCMgine Waveform Tool | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 36 % |
| Screen Dimension Test (2 Fassungen) | Chris Covell | Test, Werkzeug, Lehrstück | 540 | 36 % |
| SCSI Test | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 51 % |
| Seek Test 2 | pce-devel | Test, Werkzeug, Lehrstück | 540 | 38 % |
| Sound samples (2 Fassungen) | langel dev kit | Test, Werkzeug, Lehrstück | 540 | 31 % |
| Sprite | rgalland | Test, Werkzeug, Lehrstück | 540 | 31 % |
| Squirrel (2 Fassungen) | Aetherbyte | Test, Werkzeug, Lehrstück | 540 | 57 % |
| Squirrel sample | soiaf | Test, Werkzeug, Lehrstück | 540 | 33 % |
| SuperGrafx scroll | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 44 % |
| SuperGrafx test (2 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 50 % |
| System Card hello (2 Fassungen) | John Brandwood / HuC | Test, Werkzeug, Lehrstück | 540 | 34 % |
| Tutorial 1 | soiaf | Test, Werkzeug, Lehrstück | 540 | 20 % |
| Tutorial 2 | soiaf | Test, Werkzeug, Lehrstück | 540 | 20 % |
| Tutorial 3 | soiaf | Test, Werkzeug, Lehrstück | 540 | 36 % |
| Tutorial 4 | soiaf | Test, Werkzeug, Lehrstück | 540 | 29 % |
| Tutorial 5 | soiaf | Test, Werkzeug, Lehrstück | 540 | 54 % |
| Tutorial 6 | soiaf | Test, Werkzeug, Lehrstück | 540 | 29 % |
| Tutorial 7 | soiaf | Test, Werkzeug, Lehrstück | 540 | 30 % |
| View Area | soiaf | Test, Werkzeug, Lehrstück | 540 | 30 % |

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
| Bildaufbau | `tests/pictures.c`: 800 Zufallsbilder, auch mit Fenstern und Prioritäten des SuperGrafx, so wie vor der Beschleunigung. Ebenso alle 170 Programme, je 700 Bilder |
| Recompiler gegen Interpreter | über 4000 Zufallsprogramme, keine Abweichung durch den Recompiler |
| Spielstand speichern und laden (PC) | alle 170 Programme laufen danach gleich weiter |
| CD mit Tönen | Musik läuft in Schleife, Tonhöhe stimmt, keine Aussetzer |
| Menü, CD-Wechsel, Spielstand auf der VMU, GDI und CDI | in Flycast ausprobiert |
| Arcade Card | **nicht bestätigt**, das einzige Testprogramm verlangt zugleich ein SuperGrafx und hielt an |
| Spielstand auf SD-Karte, Deckel öffnen, echte CDs | **nicht geprüft** |

Lizenz: GPL v3 oder neuer, `tools/gdicreator/resources/pcecd/LICENCE.TXT`. Die Schriften Shinonome und font8x8 sind gemeinfrei.
Portierung und Emulator: Pascal Papara.
