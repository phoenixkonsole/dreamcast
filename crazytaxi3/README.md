# Konverter für die PC-Demo von Crazy Taxi 3

Liest Modelle, Bilder und Kollision deiner eigenen Demo und schreibt sie in Formaten, die zur Dreamcast passen: Dreiecke in Reihen,
Ecken mit 16 Bit, Bilder mit VQ und kleineren Kopien. Das Programm in `game/` geht damit denselben Weg wie die Demo.
**Fertig ist das Spiel noch nicht**, siehe unten.

```sh
python crazytaxi3/tools/convert.py /ordner/crazytaxi3_demo.exe ZIEL             # Stadt, Taxis, Verkehr und Gegenstände
python crazytaxi3/tools/convert.py /ordner/entpackt ZIEL --banks all            # alle Modelle
python -m pytest crazytaxi3/tests                                               # mit CT3_DEMO=/ordner/entpackt auch gegen die Demo
```

Gebraucht werden Python, numpy und Pillow. Aus der Demo wird nichts gestartet, und ihr Programmcode wurde nicht gelesen; die Formate ergaben sich
aus den Datendateien. Der Konverter lädt nichts herunter, und in diesem Repository liegen keine Daten der Demo.

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Die Lizenz der Demo verbietet Weitergabe und auch Analyse und
Bearbeitung; ob du sie trotzdem umwandeln darfst, hängt von deinem Land ab. Dieses Projekt gehört nicht zu Sega.

## Auf der Dreamcast

```sh
source $KOS_BASE/environ.sh
make -C crazytaxi3/game DATA=/voller/pfad/zu/ZIEL            # build/crazytaxi3/ct3demo.cdi und gdi/
make -C crazytaxi3/game DATA=/voller/pfad/zu/ZIEL TOUR=1     # geht von selbst durch alles, zum Testen; 2: gleich an die Arbeit
```

Stick lenkt, R gibt Gas, L bremst, A legt den Gang D ein, B den Gang R. In den Menüs: hoch, runter, A oder Start, B zurück.

Ablauf, Lage der Bilder, Zeiten, Kamera und Licht sind am Bildschirm des Originals gemessen:

| Teil | Stand |
|---|---|
| Firmenzeichen, Titel, beide Menüs, Ladebild | wie im Original |
| Wahl des Fahrers | ja, ohne die tanzende Figur; nur Angel |
| Stadt bei Nacht, Taxi, Uhr, Einnahmen, Gang | ja; in der Ferne fehlen kleine Dreiecke, wo zu viel zu sehen ist, sinkt die Sichtweite |
| HERE WE GO!, TIME UP, GAME OVER | ja; danach wieder MODE SELECTION |
| Kameraflug und Einsteigen am Anfang | fehlt |
| Fahrer im Taxi, Verkehr, Fahrgäste, Fahrpreis, Pfeil, Ergebnisseite | fehlt |
| Fahrgefühl, Sonderbewegungen (Dash, Drift, Sprung) | erst grob, die Aufnahmen der Demo sind noch nicht verglichen |
| Ton und Musik | fehlt |

In Flycast mit 16 MB: 9 MB Speicher belegt, 0,4 MB Grafikspeicher frei, am Start etwa 30 Bilder in der Sekunde, sonst 30 bis 47.
Auf einer echten Konsole lief es noch nicht.

## Was gelesen wird

| Datei | Inhalt | Stand |
|---|---|---|
| `bankNN.mdl`, `bankNN.art` | Modelle und Bilder | vollständig; Beschreibung in `tools/ctdata/` |
| `collision/col_lv.bin` | Flächen der Stadt mit Untergrund | Flächen ja, das Gitter dazu nicht |
| `replay/rpy_car_adv_lv.bin` | wo das Taxi beginnt | ja |
| `*.png`, `sprites/*.art`, `avi/loading.avi` | Bilder für Menüs und Anzeigen | was gebraucht wird |
| `setobj/`, `spline/`, `people/`, `se/`, `fcvdata*.bin` | Gegenstände, Wege, Figuren, Klänge | noch nicht |

Die Formate der Ausgabe stehen oben in `tools/convert.py`. Schattenkörper und Bewegungen werden nicht übernommen. Bilder mit zwei Lagen werden
zu einer: Die weiche Lage wird zur Farbe der Ecken. Licht der Nacht, eingebackenes Licht und Farben des Materials
werden zu einer Farbe je Ecke. Eingeknickte Vierecke der Kollision werden in zwei Dreiecke geteilt.
