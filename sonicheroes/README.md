# Konverter für die PC-Version von Sonic Heroes

Liest Level, Modelle, Bilder, Kollision, Musik und Töne aus deiner eigenen PC-Version (Demo oder Vollversion) und schreibt sie in Formaten, die zur
Dreamcast passen: Dreiecke in Reihen, Ecken mit 16 Bit, Bilder mit VQ und kleineren Kopien, Ton als ADPCM.

**Das ist ein Konverter, kein Port.** Das Spiel selbst (Steuerung, Regeln, Ablauf) ist nicht dabei und wird hier nicht nachgebaut.

```sh
python sonicheroes/tools/convert.py /ordner/heroes_trial.exe ZIEL            # die Demo, so wie sie heruntergeladen wurde
python sonicheroes/tools/convert.py "/ordner/SONICHEROES" ZIEL --levels s01  # ein installiertes Spiel, nur ein Level
python -m pytest sonicheroes/tests                                           # mit HEROES=/ordner/heroes_trial.exe auch gegen die Demo
```

Gebraucht werden Python, numpy und Pillow. Aus dem Spiel wird nichts gestartet, und sein Programmcode wurde nicht gelesen. In diesem Repository
liegen keine Daten des Spiels. Die Demo (`heroes_trial.zip`, 139 MB, mit dem Level `s01`) gibt es bei
[archive.org](https://archive.org/details/heroes_trial).

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Lies die Lizenz deiner Version: Sie kann Bearbeiten und Weitergeben verbieten.
Dieses Projekt gehört nicht zu Sega.

## Was gelesen wird

| Datei | Inhalt | Stand |
|---|---|---|
| `heroes_trial.exe`, `dvdroot.dat`, `bgm.dat` | Behälter der Demo | vollständig |
| `.one`, `PRS` | gepackte Archive | vollständig |
| `sNN.one`, `textures/sNN.txd` | Level und Bilder | Formen, Farben, Bilder; bewegte Bilder stehen still |
| `sNN_blk.bin` | welche Teile man von wo sieht | ja |
| `collisions/*.cl` | Flächen mit Art und Richtung | Flächen ja, der Suchbaum dazu nicht |
| `*_dff.one`, `comobj.one`, `en_*.one`, `sNNobj.one` | Figuren, Gegner, Gegenstände | in Grundhaltung |
| `bgm/*.adx`, `sound/*.pac` | Musik, Töne | ja, einkanalig |
| `*_anm.one`, `*.uvb` | Bewegungen | noch nicht |
| `sNN_db.bin`, `_pb`, `_p1` | was wo im Level steht | noch nicht |

Die Demo wird in etwa 20 Sekunden zu 12 MB. Die Vollversion ist noch nicht getestet, nur ihr Aufbau als Ordner `dvdroot` ist vorgesehen.
Die Formate der Ausgabe stehen oben in `tools/shdata/bank.py`, `convert.py` und `sound.py`.
