# Doom 3 Dreamcast Image Creator

© 2026 Pascal Papara, GPL v3

[English](#english) · [Deutsch](#deutsch)

## English

Makes a disc image for the Dreamcast from your own data of Doom 3 or
[The Dark Mod](#the-dark-mod). Runs on Windows, macOS and Linux. Game data is not included.

1. Start the program (`Doom3DC-Creator`). It uses the language of your system;
   switch it at the top right, or on the command line with `--lang en` or `de`.
2. Choose the folder with the game data: `Doom 3/base` of the full version
   (with patch 1.3.1) or `demo` of the demo. The BFG Edition does not work.
3. Choose the output folder and formats, then "Create image". The demo takes a
   good three minutes on four cores, the full version much longer.

| Output | Use |
|---|---|
| GDI | Emulators (Flycast, Redream) and optical drive emulators (GDEMU, MODE). Cannot be burned. |
| CDI | Burning to an 80 minute CD-R, on Windows with DiscJuggler or ImgBurn (with the CDI plugin) |
| CD tracks | Burning with `cdrecord`/`wodim` (Linux, macOS) |

If not everything fits on one disc, you get several (`…_Disc1`, `…_Disc2`).
"New Game" then starts the first map of that disc.

To burn the tracks, without ejecting the CD in between:

```sh
wodim dev=/dev/sr0 speed=8 -multi -audio Doom3_audio.raw
wodim dev=/dev/sr0 speed=8 -multi -xa Doom3_data.iso
```

**Which consoles boot CD-Rs?** Most of them. Units built from about November
2000 on lack the necessary MIL-CD support.

**Warning at the first start:** The program is not signed. Windows: "More
info", "Run anyway". macOS: System Settings, Privacy & Security, "Open Anyway".

**Sharing:** The images contain data by id Software and are only for yourself.

### Command line and source code

```sh
pip install -r tools/gdicreator/requirements.txt
python tools/gdicreator/gdicreator.py                      # window
python tools/gdicreator/gdicreator.py DATA OUTPUT --cdi --maps mars_city1,mc_underground
```

`resources/` holds the Dreamcast program and the helper programs. After changes
to the engine, make them again with `make -C dc creator`. The finished programs
are built by `.github/workflows/gdicreator.yml`.

### The Dark Mod

Choose the folder with `tdm_base01.pk4` instead. The list then shows the
missions from its folder `fms`. **Add mission …** adds more of them: pick the
`.pk4` files, for example from [thedarkmod.com](https://www.thedarkmod.com/missions/).
The game folder stays as it is. Every selected mission makes an image of its
own, in about five minutes.

```sh
python tools/gdicreator/gdicreator.py DARKMOD OUTPUT --gdi --mission my_mission.pk4
```

The port is based on version 2.0. The program warns about missions that ask for
a newer one; they may not work. The data is free of charge but has its own licences: do not
share the images. Details (German): [docs/THE_DARK_MOD.md](../../docs/THE_DARK_MOD.md).
The source code of `resources/tdm` is in the branch `the-dark-mod-dc`; after
changes there: `make -C dc GAME=tdm creator`.

## Deutsch

Erzeugt aus deinen eigenen Daten von Doom 3 oder [The Dark Mod](#the-dark-mod-1)
ein Disc-Image für den Dreamcast.
Läuft unter Windows, macOS und Linux. Spieldaten sind nicht enthalten.

1. Programm starten (`Doom3DC-Creator`). Die Sprache folgt dem System und lässt
   sich oben rechts umschalten, in der Kommandozeile mit `--lang de` oder `en`.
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

### Kommandozeile und Quelltext

```sh
pip install -r tools/gdicreator/requirements.txt
python tools/gdicreator/gdicreator.py                      # Fenster
python tools/gdicreator/gdicreator.py DATEN ZIEL --cdi --maps mars_city1,mc_underground
```

`resources/` enthält das Dreamcast-Programm und die Hilfsprogramme. Nach
Änderungen an der Engine neu erzeugen: `make -C dc creator`. Die fertigen
Programme baut `.github/workflows/gdicreator.yml`.

### The Dark Mod

Stattdessen den Ordner mit `tdm_base01.pk4` wählen. Die Liste zeigt dann die
Missionen aus dessen Ordner `fms`. **Mission hinzufügen …** nimmt weitere auf:
einfach die `.pk4`-Dateien auswählen, zum Beispiel von
[thedarkmod.com](https://www.thedarkmod.com/missions/). Der Spielordner bleibt
unverändert. Jede gewählte Mission bekommt ein eigenes Image, das dauert jeweils
etwa fünf Minuten.

```sh
python tools/gdicreator/gdicreator.py DARKMOD ZIEL --gdi --mission meine_mission.pk4
```

Der Port basiert auf Version 2.0. Verlangt eine Mission eine neuere, warnt das
Programm; sie läuft dann vielleicht nicht. Die Daten sind kostenlos, haben aber eigene
Lizenzen: Images nicht weitergeben. Mehr in
[docs/THE_DARK_MOD.md](../../docs/THE_DARK_MOD.md). Der Quelltext
zu `resources/tdm` liegt im Branch `the-dark-mod-dc`, nach Änderungen dort:
`make -C dc GAME=tdm creator`.
