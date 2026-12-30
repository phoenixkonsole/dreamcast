# Konverter für die PC-Demo von Crazy Taxi 3

Liest Modelle, Bilder und Kollision deiner eigenen Demo und schreibt sie in Formaten, die zur Dreamcast passen: Dreiecke in Reihen,
Ecken mit 16 Bit, Bilder mit VQ und kleineren Kopien. Das Programm in `game/` geht damit denselben Weg wie die Demo.
Was noch fehlt oder geschätzt ist, steht unten.

```sh
python crazytaxi3/tools/convert.py /ordner/crazytaxi3_demo.exe ZIEL             # Stadt, Taxis, Verkehr und Gegenstände
python crazytaxi3/tools/convert.py /ordner/entpackt ZIEL --banks all            # alle Modelle
python -m pytest crazytaxi3/tests                                               # mit CT3_DEMO=/ordner/entpackt auch gegen die Demo
```

Gebraucht werden Python, numpy und Pillow, für die Musik `miniaudio` oder `ffmpeg`. Aus der Demo wird nichts gestartet, und ihr Programmcode wurde nicht gelesen; die Formate ergaben sich
aus den Datendateien. Der Konverter selbst lädt nichts herunter; das macht auf Wunsch der [GDI Creator](../tools/gdicreator/README.md#crazy-taxi-3-1). In diesem Repository liegen keine Daten der Demo.

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Die Lizenz der Demo verbietet Weitergabe und auch Analyse und
Bearbeitung; ob du sie trotzdem umwandeln darfst, hängt von deinem Land ab. Dieses Projekt gehört nicht zu Sega.

## Auf der Dreamcast

```sh
source $KOS_BASE/environ.sh
make -C crazytaxi3/game DATA=/voller/pfad/zu/ZIEL            # build/crazytaxi3/ct3demo.cdi und gdi/
make -C crazytaxi3/game DATA=/voller/pfad/zu/ZIEL TOUR=1     # geht von selbst durch alles, zum Testen; 2: gleich an die Arbeit, 3: und gleich ans Ende,
                                                             # 4: Gegenstände, Gruppe, knappes Vorbeifahren, 5: zeigt alles nacheinander
make -C crazytaxi3/game creator                              # Programm für den GDI Creator, ohne Daten der Demo
```

Stick lenkt, R gibt Gas, L bremst, A legt den Gang D ein, B den Gang R, X oder Y springt. Dash: A und Gas zugleich. Drift: bei Tempo lenken und
kurz nacheinander B und A. In den Menüs: hoch, runter, A oder Start, B zurück.

Ablauf, Lage der Bilder, Zeiten, Kamera und Licht sind am Bildschirm des Originals gemessen:

| Teil | Stand |
|---|---|
| Firmenzeichen, Titel, beide Menüs, Ladebild | wie im Original |
| Wahl des Fahrers | ja, mit Tanz und Schatten; nur Angel, wie in der Demo |
| Kameraflug, Sprung ins Taxi, Flugzeug, HERE WE GO! | ja |
| Stadt bei Nacht, Taxi, Uhr, Einnahmen, Gang | ja; in der Ferne fehlen kleine Dreiecke, wo zu viel zu sehen ist, sinkt die Sichtweite |
| Verkehr und Fußgänger | ja, 14 Autos auf den Spuren der Demo und 12 Menschen zugleich |
| Fahrgäste, Ringe, Pfeil, Fahrpreis, Zeit, Bewertung | ja, auch Gruppen mit bis zu drei Zielen nacheinander; Trinkgeld gibt es nur für knappes Vorbeifahren |
| Gegenstände auf der Straße | ja, 522 an den Plätzen der Demo; sie fliegen weg, wenn das Taxi sie trifft |
| Reifenqualm | ja, beim Anfahren, Bremsen, Driften und beim Dash |
| TIME UP, Ergebnisseite, GAME OVER | ja; danach wieder MODE SELECTION |
| Fahrgefühl | Anfahren und Höchstgeschwindigkeit nach einer Aufnahme; Dash, Drift, Sprung und Lenkung nach Gefühl |
| Ton und Musik | ja |

**Geschätzt, weil keine gelesene Datei es sagt:** wo die Ziele liegen und wie sie heißen (nach Schildern und Gebäuden auf ihren Bildern; elf unklare
Ziele kommen nicht vor), die Klänge für Aufprall, Hupe, Wasser und Geld, ab wann es welche Klasse und welche Bewertung gibt, der Fahrpreis
(aus einer einzigen Fahrt), wie viele Menschen zu einer Gruppe gehören (passt zu den zwei Schildern, die in der Aufnahme zu sehen sind), was Gruppen
zahlen und wie viel Zeit sie mitbringen, und wie weit Gegenstände fliegen.

In Flycast mit 16 MB: 9,7 MB Speicher belegt, 0,2 MB Grafikspeicher frei, meist 25 bis 38 Bilder in der Sekunde.
Auf einer echten Konsole und mit einem Controller lief es noch nicht.

## Was gelesen wird

| Datei | Inhalt | Stand |
|---|---|---|
| `bankNN.mdl`, `bankNN.art` | Modelle und Bilder | vollständig; Beschreibung in `tools/ctdata/` |
| `collision/col_lv.bin` | Flächen der Stadt mit Untergrund | Flächen ja, das Gitter dazu nicht |
| `replay/rpy_car_adv_lv.bin` | wo das Taxi beginnt | ja |
| `*.png`, `sprites/*.art`, `avi/loading.avi` | Bilder für Menüs und Anzeigen | was gebraucht wird |
| `fcvsel.bin`, `fcvdata*.bin` | Bewegungen der Figuren | ja |
| `spline/`, `people/`, `pasdat/`, `landmark_lv.bin` | Spuren, Fußgänger, Fahrgäste, Bilder der Ziele | was gebraucht wird |
| `se/`, `aiff/`, `music/` | Klänge, Motor, Musik | ja |
| `setobj/sobj_c2.bin` | Gegenstände auf der Straße | ja; welches Modell zu welcher Art gehört, ergab sich aus Höhe und Größe |

Die Formate der Ausgabe stehen oben in `tools/ctdata/convert.py`. Schattenkörper werden nicht übernommen. Bilder mit zwei Lagen werden
zu einer: Die weiche Lage wird zur Farbe der Ecken. Licht der Nacht, eingebackenes Licht und Farben des Materials
werden zu einer Farbe je Ecke. Eingeknickte Vierecke der Kollision werden in zwei Dreiecke geteilt.
