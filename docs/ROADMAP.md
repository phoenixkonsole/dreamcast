# Roadmap

Jeder Meilenstein endet mit etwas, das sich auf echter Hardware oder im
Emulator (Flycast) prüfen lässt.

## M0 – Fundament ✅ (dieser Stand)
- [x] Engine-Quellcode übernommen (dhewm3, GPLv3), ohne Editor/Tools/Erweiterung
- [x] Toolchain-Skript (KallistiOS, GCC 15 für SH-4)
- [x] Konverter: pk4-Dateisystem mit Original-Lookup-Regeln, Demo-/Vollversion-Erkennung
- [x] Konverter: Material-Parser, Image-Programme (heightmap, addnormals, ...), DDS-Decoder
- [x] Konverter: PVR-VQ-Texturen und Normal-Maps im PVR-Bump-Format
- [x] Tests mit synthetischen Daten

## M0.5 – Test mit echten Daten ✅
- [x] Offizielle Doom-3-Demo (Linux v1.1.1286, SHA256 geprüft) als Testdatensatz
- [x] Alle 6.284 Materialien geparst, 2.935 Texturen ohne Fehler konvertiert (25 MB)
- [x] `.proc`-Parser: Areas, Portale, Geometrie- und Texturbedarf pro Area gemessen
- [x] Kollision/KI/Entities gemessen (`world`): Kollision ist der Engpass → kompaktes Format
- [x] Segmentierungsplaner (`segments`): Demo-Karten brauchen 1 bzw. 2 Segmente

## M1 – Die Engine läuft auf dem SH-4 (headless)
- [x] `idlib` für SH-4 kompilieren: `make -C dc` erzeugt `build/dc/libidlib.a`
  (Code: 727 KB mit `-O2`, 535 KB mit `-Os` → Mischung: `-O2` nur für Mathe/Geometrie)
- [x] Kompilier-Bestandsaufnahme: **184 von 191** Engine-Dateien kompilieren für den SH-4
  (Framework, Spiellogik, KI, Physik, Skript-VM, Kollision, Renderer-Frontend, GUI, Sound)
  - OpenGL- und OpenAL-Typen über eigene Header in `dc/include` (keine Implementierung)
  - Headless-Modus über die upstream-Stubs `stub_gl.cpp` / `edit_stub.cpp` (OpenAL ist seit M5 durch den AICA ersetzt)
- [x] Plattformschicht `dc/sys` statt SDL: `dc_threads.cpp` (pthreads/KOS-Threads),
  `dc_sys.cpp` (CPU, Ereigniswarteschlange, GLimp 640×480, Werkzeug-Stubs), `dc_net.cpp`
  (nur `localhost`). Eingabe über Maple und GD-ROM/SD folgen mit dem Startvorgang.
- [x] **Alles linkt:** `make -C dc` erzeugt `build/dc/doom3.elf` (Spiellogik statisch gelinkt)
- [x] Statischen Speicher halbiert: 22 MB → **8,3 MB** (3,6 MB Code + 4,6 MB BSS).
  PC-Puffer unter `ID_DREAMCAST_PORT` verkleinert:

  | Puffer | PC | Dreamcast |
  |---|---|---|
  | Usercmd-Protokoll (`sessLocal`) | 7,6 MB (1 h) | 0,1 MB (1 min) |
  | Netzwerk-Server/-Client (32 → 4 Slots) | 2,7 MB | 0,5 MB |
  | Stencil-Schatten-Puffer (PVR nutzt Modifier Volumes) | 1,9 MB | 0,2 MB |
  | Debug-Linien/-Polygone/-Text | 1,1 MB | 0,03 MB |
  | Konsolen-Puffer | 0,4 MB | 0,1 MB |
  | `gameLocal.clientEntityStates` (32 → 4 Spieler) | 0,5 MB | 0,06 MB |

- [x] Statisch reservierten Speicher auf 6,24 MiB reduziert. Die Skript-VM
  reserviert Anweisungen blockweise und legt die Standardwerte der Variablen
  nach Bedarf an.
- [x] Demo-Sitzung ohne grafische Menüs starten und 300 Engine-Durchläufe prüfen
- [ ] Interaktive Konsole und Eingabe
- [x] Decls und Skripte der Demo laden (zunächst noch vom Text, RAM-Messung)
- [x] Speicherbelegung der Sitzung in ARCHITEKTUR.md dokumentieren
- [ ] Speicher für das erste Kartensegment freigeben
  - [x] Kartentest in Flycast: `make-test-disc.sh --map … --overlay …`,
    `test-flycast.sh --map`, Startdatei `dc_startup.cfg`
  - [x] Analyse-Build (`make -C dc analysis`) für massif-Profile
  - [x] Engine-Overlay im Konverter (`convert.py engine`): `.proc`-Skelett,
    `.map` nur mit Entities. Render-Welt lädt in Flycast mit 0,4 MB.
  - [x] Unnötige Lasten beim Levelstart entfernt (Bilder, Videos,
    GUI-Vorladen, Silhouettenkanten): Spitze 89 → 69 MB
  - [x] Skripte vorkompiliert, Skript-VM 2,9 → 2,4 MB, Disc-Blockcache:
    Start bis Menü in Flycast 56 → 14 s
  - [x] Grundbedarf nach dem Start 8,7 → 6,3 MB (Namenspools, kompakte
    Skript-VM, kleinerer Partikelpuffer); `.map` lädt jetzt in Flycast
  - [ ] Grundbedarf weiter senken (Ziel ≤ 6 MB)
  - [x] Binäres Kollisionsformat `.dcm` mit Streaming-Loader (Text 7,4 MB entfällt)
  - [x] Kompakte Kollisionsstrukturen, Stufe 1 (5,55 → 4,34 MB, Traces bitgleich)
  - [ ] Kompakte Kollisionsstrukturen, Stufe 2 (Polygone, Brushes, Knoten)
  - [ ] Segmente begrenzen auch Entities, Animationen und Modelle

## M2 – Erste Bilder
- [x] Testhalle und Frachtbucht mit Metalltextur, Vertex-Beleuchtung und manuellem Wechsel
- [x] Einzelnen .proc-Bereich exportieren und mit freier Kamera als farbige Dreiecke anzeigen (eigene Testhalle in Flycast)
- [x] PC-Demo-Menü mit PowerVR2 darstellen und per Maple bedienen (angepasste Untermenüs)
- [ ] Konverter: `.proc` → Weltgeometrie pro Area (PVR-Strips), Texturen pro Area gruppiert
- [ ] PVR-Backend: Weltgeometrie mit Diffuse-Texturen, Portal-Culling aus dem Frontend
- [ ] Freie Kamera durch die erste Demo-Karte

## M3 – Licht
- [ ] Konverter: Lightmap-Backen der statischen Lichter (mit Normal-Maps)
- [x] Animierte Lichter als Vertex-Ebenen
- [x] Taschenlampe und Mündungsfeuer (pro Vertex, addierender Durchgang, mit Bumpmapping des PVR)
- [x] Modifier-Volume-Schatten für Figuren, Türen, Kisten und andere Gegenstände

## M4 – Spielbar
- [x] Binäres Kollisionsformat schreiben + Engine-Loader dafür
- [x] Karten in Segmente geteilt: Entities und Kollision pro Segment
- [x] KI-Daten binär und pro Segment
- [x] Animationen binär, Bilddaten bei Bedarf in einen Cache
- [x] Kartenskripte segmentfest
- [x] Segmentübergänge in der Engine (Laden, Entity-Zustand sichern)
- [ ] MD5-Modelle/Animationen konvertiert, CPU-Skinning mit SH-4-Vektorbefehlen
- [ ] Spiellogik mit 30 Hz, Gegner-KI, Waffen
- [ ] Controller, Maus und Tastatur
- [ ] Ergebnis: Die Demo ist von Anfang bis Ende spielbar

## M5 – Ton & GUI
- [x] AICA-Backend, ADPCM-Konvertierung, Streaming von Sprache/Musik
- [ ] Interaktive GUI-Flächen und PDA
- [x] Menüs, Speicherstände auf der VMU

## M6 – Vollversion & Feinschliff
- [ ] Alle Karten der Vollversion segmentiert und getestet
- [ ] Disc-Image-Erzeugung (CDI für CD-R, GDI für GDEMU/MODE)
- [ ] Performance: 30 fps-Ziel, Detailstufen
