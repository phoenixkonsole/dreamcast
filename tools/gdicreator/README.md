# Doom 3 Dreamcast Image Creator

© 2026 Pascal Papara, GPL v3

Erzeugt aus deinen eigenen Doom-3-Daten ein Disc-Image für den Dreamcast.
Läuft unter Windows, macOS und Linux. Spieldaten sind nicht enthalten.

1. Programm starten (`Doom3DC-Creator`).
2. Ordner mit den Spieldaten wählen: `Doom 3/base` der Vollversion (mit
   Patch 1.3.1) oder `demo` der Demo. Die BFG Edition geht nicht.
3. Zielordner und Ausgabe wählen, „Image erstellen“. Die Demo braucht auf vier
   Kernen gut drei Minuten, die Vollversion deutlich länger.

| Ausgabe | Wofür |
|---|---|
| GDI | Emulatoren (Flycast, Redream) und Laufwerksersatz (GDEMU, MODE). Lässt sich nicht brennen. |
| CDI | Brennen auf eine 80-Minuten-CD-R, unter Windows mit DiscJuggler oder ImgBurn (mit CDI-Plugin) |
| CD-Tracks | Brennen mit `cdrecord`/`wodim` (Linux, macOS) |

Passt nicht alles auf eine Disc, entstehen mehrere (`…_Disc1`, `…_Disc2`). „New
Game“ startet dann die erste Karte der jeweiligen Disc.

Tracks brennen, ohne die CD dazwischen auszuwerfen:

```sh
wodim dev=/dev/sr0 speed=8 -multi -audio Doom3_audio.raw
wodim dev=/dev/sr0 speed=8 -multi -xa Doom3_data.iso
```

**Welche Konsolen starten CD-Rs?** Die meisten. Etwa ab November 2000 gebaute
Geräte haben die nötige MIL-CD-Unterstützung nicht mehr.

**Warnung beim ersten Start:** Das Programm ist nicht signiert. Windows:
„Weitere Informationen“, „Trotzdem ausführen“. macOS: Systemeinstellungen,
Datenschutz & Sicherheit, „Dennoch öffnen“.

**Weitergabe:** Die Images enthalten Daten von id Software und sind nur für
dich selbst.

## Kommandozeile und Quelltext

```sh
pip install -r tools/gdicreator/requirements.txt
python tools/gdicreator/gdicreator.py                      # Fenster
python tools/gdicreator/gdicreator.py DATEN ZIEL --cdi --maps mars_city1,mc_underground
```

`resources/` enthält das Dreamcast-Programm und die Hilfsprogramme. Nach
Änderungen an der Engine neu erzeugen: `make -C dc creator`. Die fertigen
Programme baut `.github/workflows/gdicreator.yml`.
