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

**Status:** Frühe Entwicklung, Meilenstein M0 (Fundament). Noch nicht
spielbar. Siehe [docs/ROADMAP.md](docs/ROADMAP.md).

## Aufbau

| Ordner | Inhalt |
|---|---|
| `engine/` | id-Tech-4-Engine (dhewm3, GPLv3), wird für den SH-4 angepasst |
| `tools/d3dc/` | PC-Konverter: Originaldaten → Dreamcast-Daten |
| `docs/` | [Architektur](docs/ARCHITEKTUR.md) und [Roadmap](docs/ROADMAP.md) |
| `dc/` | Dreamcast-Build (KallistiOS): `source $KOS_BASE/environ.sh && make -C dc` |
| `scripts/` | Toolchain-Einrichtung |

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
