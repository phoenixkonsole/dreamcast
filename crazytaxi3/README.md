# Konverter für die PC-Demo von Crazy Taxi 3

Liest Modelle, Bilder und Kollision deiner eigenen Demo und schreibt sie in Formaten, die zur Dreamcast passen: Dreiecke in Reihen,
Ecken mit 16 Bit, Bilder mit VQ und kleineren Kopien. **Ein spielbares Spiel ist das noch nicht**, und auf einer Dreamcast
oder in einem Emulator wurden die Dateien noch nicht geladen.

```sh
python crazytaxi3/tools/convert.py /ordner/crazytaxi3_demo.exe ZIEL             # Stadt, Taxis, Verkehr und Gegenstände
python crazytaxi3/tools/convert.py /ordner/entpackt ZIEL --banks all            # alle Modelle
python -m pytest crazytaxi3/tests                                               # mit CT3_DEMO=/ordner/entpackt auch gegen die Demo
```

Gebraucht werden Python und numpy. Aus der Demo wird nichts gestartet, und ihr Programmcode wurde nicht gelesen; die Formate ergaben sich
aus den Datendateien. Der Konverter lädt nichts herunter, und in diesem Repository liegen keine Daten der Demo.

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Die Lizenz der Demo verbietet Weitergabe und auch Analyse und
Bearbeitung; ob du sie trotzdem umwandeln darfst, hängt von deinem Land ab. Dieses Projekt gehört nicht zu Sega.

## Was gelesen wird

| Datei | Inhalt | Stand |
|---|---|---|
| `bankNN.mdl`, `bankNN.art` | Modelle und Bilder | vollständig; Beschreibung in `tools/ctdata/` |
| `collision/col_lv.bin` | Flächen der Stadt mit Untergrund | Flächen ja, das Gitter dazu nicht |
| `setobj/`, `spline/`, `people/`, `se/`, `fcvdata*.bin` | Gegenstände, Wege, Figuren, Klänge | noch nicht |

Die Formate der Ausgabe stehen oben in `tools/convert.py`. Schatten und Bewegungen werden nicht übernommen. Bilder mit zwei Lagen werden
zu einer: Die weiche Lage wird zur Farbe der Ecken.
