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
aus den Datendateien. Drei Tabellen liegen nur im Datenteil von `ct3demo.exe`: die Flächen der Ziele, die Lampen und die Körper der Gegenstände.
Der Konverter liest sie aus deiner eigenen Demo (`tools/ctdata/program.py`). Der Konverter selbst lädt nichts herunter; das macht auf Wunsch der [GDI Creator](../tools/gdicreator/README.md#crazy-taxi-3-1). In diesem Repository liegen keine Daten der Demo.

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Die Lizenz der Demo verbietet Weitergabe und auch Analyse und
Bearbeitung; ob du sie trotzdem umwandeln darfst, hängt von deinem Land ab. Dieses Projekt gehört nicht zu Sega.

## Auf der Dreamcast

```sh
source $KOS_BASE/environ.sh
make -C crazytaxi3/game DATA=/voller/pfad/zu/ZIEL            # build/crazytaxi3/ct3demo.cdi und gdi/
make -C crazytaxi3/game DATA=/voller/pfad/zu/ZIEL TOUR=1     # geht von selbst durch alles, zum Testen; 2: gleich an die Arbeit, 3: und gleich ans Ende,
                                                             # 4: Gegenstände, Gruppe, knappes Vorbeifahren, 5: zeigt alles nacheinander,
                                                             # 6: die Plätze aus `game/poses.h`, zum Vergleich mit Bildern der Demo
make -C crazytaxi3/game creator                              # Programm für den GDI Creator, ohne Daten der Demo
```

Stick lenkt, R gibt Gas, L bremst, A legt den Gang D ein, B den Gang R, X oder Y springt. Dash: erst B, dann A und
Gas zugleich; wie in der Demo zählt nur der Wechsel von R nach D. Drift: bei Tempo lenken und kurz nacheinander B und A. In den Menüs: hoch, runter, A oder Start, B zurück.

Ablauf, Lage der Bilder, Zeiten, Kamera und Licht sind am Bildschirm des Originals gemessen:

| Teil | Stand |
|---|---|
| Firmenzeichen, Titel, beide Menüs, Ladebild | wie im Original |
| Wahl des Fahrers | ja, mit Tanz und Schatten; nur Angel, wie in der Demo |
| Kameraflug, Sprung ins Taxi, Flugzeug, HERE WE GO! | ja |
| Stadt bei Nacht, Taxi, Uhr, Einnahmen, Gang | ja; in der Ferne fehlen kleine Dreiecke, wo zu viel zu sehen ist, sinkt die Sichtweite |
| Verkehr und Fußgänger | ja, 14 Autos auf den Spuren der Demo und 12 Menschen zugleich |
| Geparkte Autos | ja, an den 394 Plätzen der Demo, gut die Hälfte belegt und jedes Mal anders; getroffen rutschen sie weg |
| Fahrgäste, Ringe, Pfeil, Fahrpreis, Zeit, Bewertung | ja, auch Gruppen mit bis zu vier Zielen in beliebiger Reihenfolge; Trinkgeld gibt es nur für knappes Vorbeifahren |
| Gegenstände auf der Straße | ja, 522 an den Plätzen der Demo; sie fliegen, rollen und zerbrechen wie in der Demo, wenn das Taxi sie trifft |
| Reifenqualm | ja, beim Anfahren, Bremsen, Driften und beim Dash |
| TIME UP, Ergebnisseite, GAME OVER | ja; danach wieder MODE SELECTION |
| Fahrgefühl | an der laufenden Demo gemessen, siehe unten |
| Licht | wie im Original gerechnet, mit seinen 16 Gebieten |
| Ton und Musik | ja |

**Fahren.** Während die Demo lief, wurden Ort, Richtung und Tempo ihres Taxis 60-mal in der Sekunde aus dem Speicher mitgelesen, ihr Programmcode
nicht. `game/car.c` bildet das nach: Anfahren, 183 km/h Spitze, Bremsen, Rückwärtsgang, Lenken je nach Tempo, Dash, Drift, Drehen auf der Stelle,
Sprung, Entlangrutschen und Abprallen an Wänden und Pfosten, Zusammenstöße mit Autos und Gegenständen. Steigungen ändern das Tempo im Original nicht. Das Tempo weicht im Mittel 0,5 bis 5 % der Spitze ab, die Richtung höchstens etwa 0,2 rad. `tests/test_drive.py` prüft es ohne Dreamcast.
Für diese Versuche wurden Ort und Tempo des Taxis und die Uhren im Speicher der laufenden Demo auch gesetzt. Nach langsamer Berührung einer
Wand wird das Taxi wie dort erst nach einem Moment wieder schneller; in diesen Versuchen weicht sein Tempo im Mittel um etwa 4 km/h ab.

**Licht.** Was die Demo an Direct3D übergibt, wurde mit dem Protokoll von Wine mitgelesen: Jeder Teil hat entweder fertige Farben oder wird beleuchtet,
und jedes Bild wird damit malgenommen, doppelt malgenommen oder dazugezählt (so der helle Boden der Mall). Das Licht am Ort des Taxis setzt sich aus
16 Gebieten zusammen; an zehn Messpunkten stimmte es auf 0,001. Doppelt helle Bilder werden schon beim Umwandeln aufgehellt, weil die PowerVR2 das nicht kann;
wo dasselbe Bild auch dunkel vorkommt, gehen dabei Spitzen verloren. Menschen, Autos und Gegenstände werden Ecke für Ecke beleuchtet, der Lack des Taxis spiegelt.
Alles, was leuchtet, legt die Demo noch einmal weichgezeichnet und 1,5-mal so stark über das ganze Bild. Dafür fehlt der PowerVR2 hier die Zeit. Deshalb stecken die
weichen Kopien schon in den Bildern (`tools/ctdata/halo.py`), Leuchtzeichen mit Löchern bekommen eine weiche Auflage, und an den Rändern liegen Säume aus Licht,
auf dem Bildschirm überall gleich breit (9 Punkte). Säume und Auflagen reichen 150 m weit.

**Fahrgäste.** Fahrpreis (2,5 Cent je Einheit Weg), Zeit (34 s und 0,11/60 s je Einheit), Trinkgeld für übrige Zeit (10 Cent je 1/60 s), Grenzen für SPEEDY, NORMAL und SLOW,
Farben der Schilder und Namen der 40 Ziele sind an der laufenden Demo gemessen und mit ihr verglichen; ihre Flächen kommen beim Umwandeln aus `ct3demo.exe`.

**Klänge.** Welcher Klang wozu gehört, ergab sich aus dem Vergleich von Aufnahmen der laufenden Demo mit ihren Dateien: Aufprall, Hupe, Wasser, Landung, Ankunft und Geld.
Für jede Art von Gegenstand sind zwei Klänge gemessen: beim Treffer und beim Herunterfallen (Kisten: 28 und 25). Auch die Lautstärken sind gemessen, bezogen auf die Dateien:
Musik 0,75, Stimmen 0,70, Meldungen und Hupen 0,55, Motor 0,47, Aufprall und Wasser 0,375, unabhängig vom Tempo. Hier ist alles gemeinsam auf 56 % gesenkt, damit nichts übersteuert.

**Geschätzt oder offen:** Fahrpreis und Zeit hängen am Weg zum Ziel. Die Demo rechnet ihn selbst aus; hier berechnet ihn der Konverter aus den Straßen, meist auf 10 % genau. Der Schein ist eine Näherung: Er strahlt nicht über das, was davor steht, und Autos und Menschen haben keinen. Lautstärke der quietschenden Reifen
und wie die Hupe mit der Entfernung leiser wird, sind geschätzt.

In Flycast mit 16 MB: 11,2 MB Speicher belegt, etwa 0,24 MB Grafikspeicher frei, 48 bis 60 Bilder in der Sekunde. Wird die Zeit knapp, sinkt
die Sichtweite bis auf 600 m; reicht auch das nicht, verschwinden Kleinigkeiten etwas früher.
Auf einer echten Konsole und mit einem Controller lief es noch nicht.

## Was gelesen wird

| Datei | Inhalt | Stand |
|---|---|---|
| `bankNN.mdl`, `bankNN.art` | Modelle und Bilder | Modelle, Bilder und Kacheln; Beschreibung in `tools/ctdata/` |
| `collision/col_lv.bin` | Flächen der Stadt mit Untergrund | Flächen ja, das Gitter dazu nicht |
| `collision/ikenai_sp_lv.bin` | 5666 Wände und 816 Pfosten | ja |
| `replay/rpy_car_adv_lv.bin` | wo das Taxi beginnt | ja |
| `*.png`, `sprites/*.art`, `avi/loading.avi` | Bilder für Menüs und Anzeigen | was gebraucht wird |
| `fcvsel.bin`, `fcvdata*.bin` | Bewegungen der Figuren | ja |
| `spline/`, `people/`, `pasdat/`, `landmark_lv.bin` | Spuren, Fußgänger, Fahrgäste, Bilder der Ziele | was gebraucht wird |
| `se/`, `aiff/`, `music/` | Klänge, Motor, Musik | ja |
| `setobj/pev_lv.bin` | Plätze geparkter Autos | ja |
| `setobj/sobj_c2.bin` | Gegenstände auf der Straße | ja; welches Modell zu welcher Art gehört, ergab sich aus Höhe und Größe |

Die Formate der Ausgabe stehen oben in `tools/ctdata/convert.py`. Schattenkörper werden nicht übernommen. Bilder mit zwei Lagen werden
zu einer: Die weiche Lage wird zur Farbe der Ecken. Licht der Nacht, eingebackenes Licht und Farben des Materials
werden zu einer Farbe je Ecke. Gespiegelte und begrenzte Kacheln und Lichter, die addiert werden, bleiben erhalten.
