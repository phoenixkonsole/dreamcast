# The Dark Mod auf Dreamcast – Geometrievorschau

> Das spielbare The Dark Mod steht in [THE_DARK_MOD.md](THE_DARK_MOD.md). Diese
> Seite beschreibt nur den alten Geometrie-Viewer.

Dieser Branch enthält einen experimentellen Import für lokale Missions-PK4s
mit textbasierten id-Tech-4-Dateien unter `maps/*.proc`. Voraussetzung ist
Python 3 mit NumPy. Die folgenden Befehle im Projektstamm zeigen zuerst
die Karten, dann die Raumgrößen und erzeugen schließlich ein neues Verzeichnis.
Kartennamen, Raum-IDs und Kamerakoordinaten sind Beispiele.

```sh
python3 tools/d3dc/tdm_preview.py mission.pk4
python3 tools/d3dc/tdm_preview.py mission.pk4 --map calibration
python3 tools/d3dc/tdm_preview.py mission.pk4 --map calibration \
    --area 0 0 0 0 --area 1 0 0 0 --out preview
```

Jede Angabe für `--area` besteht aus der Nummer und der Startposition X Y Z
in Weltkoordinaten. Der zweite Raum ist optional. Der Import liest die
ausgewählte Datei direkt im Archiv. Die Grenze von 64 MiB pro entpackter
PROC-Datei ist eine Vorsichtsmaßnahme des PC-Werkzeugs. Für den Dreamcast
gilt das Limit von 2.400 Dreiecken je Raum.

Die erzeugten Dateien ins Disc-Stammverzeichnis neben `1ST_READ.BIN` legen.
Build und Steuerung stehen in der [Viewer-Anleitung](../dc/viewer/README.md).
Der Viewer kann nur statische Flächen mit generierten Materialien anzeigen.
Spiellogik, Skripte, Inventar, Figuren, Ton und Missionsziele fehlen.
Eine echte TDM-Mission wurde noch nicht getestet. Der Flycast-Test verwendet
zwei eigene Kalibrierräume in einem komprimierten PK4.
