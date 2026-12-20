# Doom 3 für Sega Dreamcast (inoffizieller Port)

Ein Port der unter GPL freigegebenen id-Tech-4-Engine (Basis:
[dhewm3](https://github.com/dhewm/dhewm3)) auf den Sega Dreamcast. Das Ziel
ist die bestmögliche Version auf der Hardware, mit den nötigen Kompromissen,
und sie läuft mit den **Originaldaten**: Vollversion oder Demo.

> **Keine Spieldaten enthalten.** Du brauchst deine eigene Kopie von Doom 3
> (Ordner `base/`) oder die frei erhältliche Demo (Ordner `demo/`). Der
> Konverter wandelt sie auf deinem PC in das Dreamcast-Format um. Laut
> Demo-Lizenz dürfen aus der Demo erzeugte Daten nicht weitergegeben
> werden. Fertige Disc-Images mit Spieldaten verteilt dieses Projekt daher nie.

**Status:** Frühe Entwicklung, Meilenstein M1 (Engine-Start ohne Grafik). Noch nicht
spielbar. Siehe [docs/ROADMAP.md](docs/ROADMAP.md).

## Aufbau

| Ordner | Inhalt |
|---|---|
| `engine/` | id-Tech-4-Engine (dhewm3, GPLv3), wird für den SH-4 angepasst |
| `tools/d3dc/` | PC-Konverter: Originaldaten → Dreamcast-Daten |
| `docs/` | [Architektur](docs/ARCHITEKTUR.md) und [Roadmap](docs/ROADMAP.md) |
| `dc/` | Dreamcast-Build (KallistiOS): `source $KOS_BASE/environ.sh && make -C dc` |
| `scripts/` | Toolchain-Einrichtung |

## Start auf der Dreamcast prüfen

Nach dem Build `build/dc/doom3.elf` mit KOS-Debugausgabe starten.
Die Engine sucht unter `/cd/base/` bzw. `/cd/demo/` nach den eigenen
Spieldaten. Der Standardpfad lässt sich mit `+set fs_basepath /sd`
ändern, sofern der Loader Argumente übergibt und die SD-Karte unter
`/sd` eingehängt ist. Konfiguration und Spielstände landen vorläufig
unter `/ram` und gehen beim Neustart verloren.

Im Debuglog sollten nacheinander die Markierungen `[DC] main`,
`system ready`, `filesystem ready`, `declarations ready` und
`game initialized` erscheinen. KOS gibt dazu jeweils Heap-Statistiken
aus. „in use bytes“ erfasst die aktiven Heap-Belegungen. Statische Daten
und Stack sind darin nicht enthalten. Die letzte erreichte Markierung
grenzt Startfehler ein. Die Ausgabe ist noch keine interaktive Konsole.

### Flycast 2.7 unter Linux

Flycast akzeptiert ELF-Dateien bis 16 MiB. Das Ziel `flycast` erzeugt eine
Kopie ohne Debugsymbole. Die Originaldatei bleibt für die Fehlersuche erhalten.

```sh
make -C dc flycast
FLYCAST=/pfad/zu/flycast scripts/test-flycast.sh
```

Der Test startet ohne Disc und prüft, ob die Engine nach der Systeminitialisierung
die fehlende Datei `default.cfg` meldet. Das Zeitlimit beträgt standardmäßig
30 Sekunden und lässt sich mit `FLYCAST_TIMEOUT` anpassen.

Im Test mit lokaler Demo-Disc und 16 MiB RAM erreicht Flycast 2.7
`[DC] renderer frontend ready`. Der belegte Heap steigt beim Initialisieren
des Frontends von 5.677.136 auf 5.857.160 Bytes. OpenGL und das Vorladen von
Texturen sind für diesen Start deaktiviert. Es gibt noch keine Bildausgabe.

Die Engine liest 5.151 Sprachtexte und führt `default.cfg` aus. OpenAL
deaktiviert den Ton, weil kein Gerät verfügbar ist. Nach
`----- Initializing Game -----` scheitert eine Reservierung von 65.512 Bytes
wegen Speichermangels. Beim anschließenden Herunterfahren schlägt die
Prüfung `pagesAllocated == 0` fehl.

## Konverter benutzen

Voraussetzungen: Python 3.10+, `numpy`, `Pillow` und `pvrtex` aus KallistiOS
(wird von `scripts/setup-toolchain.sh` mitgebaut).

```sh
export KOS_BASE=/pfad/zu/kallistios
python3 tools/d3dc/convert.py scan      "/Spiele/Doom 3/base"
python3 tools/d3dc/convert.py materials "/Spiele/Doom 3/base"
python3 tools/d3dc/convert.py textures  "/Spiele/Doom 3/base" out/
python3 tools/d3dc/convert.py maps      "/Spiele/Doom 3/base" --textures out/
python3 tools/d3dc/convert.py world     "/Spiele/Doom 3/base"
python3 tools/d3dc/convert.py segments  "/Spiele/Doom 3/base"
```

Tests (laufen ohne Spieldaten):

```sh
cd tools/d3dc && python3 -m unittest discover -s tests -v
```

## Lizenz

GPLv3, siehe [engine/COPYING.txt](engine/COPYING.txt). Doom 3 ist eine Marke
von id Software. Dieses Projekt steht in keiner Verbindung zu id Software
oder ZeniMax/Bethesda.
