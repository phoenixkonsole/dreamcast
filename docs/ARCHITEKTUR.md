# Doom 3 für Dreamcast – Architektur

Dieses Dokument hält die technischen Grundsatzentscheidungen fest. Es ist die
Referenz für alle weiteren Arbeiten.

## 1. Ausgangslage

| | PC (Doom 3, 2004, Mindestanforderung) | Dreamcast |
|---|---|---|
| CPU | 1,5 GHz x86 | Hitachi SH-4, 200 MHz (schnelle Single-Float-Vektorbefehle `FIPR`/`FTRV`) |
| RAM | 384 MB | **16 MB** Hauptspeicher |
| Grafik | 64 MB, programmierbare Pipeline, Stencil-Buffer | PowerVR2 (CLX2), **8 MB** VRAM, kein Stencil, keine Shader |
| Sound | – | AICA, 2 MB Sound-RAM, 64 Kanäle |
| Datenträger | Festplatte | GD-ROM / CD-R (~700 MB, ~1,4 MB/s), optional SD-Karte |

Das Spiel braucht ungefähr den 20-fachen Speicher der Konsole. Ein „1:1-Port“
ist daher unmöglich. Der Port hat zwei Ziele:

1. **Spiellogik, Karten, Skripte und Inhalte bleiben die originalen.** Kein
   Nachbau, sondern die echte, unter GPL freigegebene id-Tech-4-Engine
   (Basis: [dhewm3](https://github.com/dhewm/dhewm3)).
2. **Optik und Datenformate werden für die Hardware neu gemacht**, und zwar
   automatisch aus den Originaldaten des Nutzers.

## 2. Zwei Teile: Konverter (PC) und Engine (Dreamcast)

```
 Originaldaten des Nutzers                   Dreamcast
 (base/*.pk4 oder demo/*.pk4)
          │
          ▼
 ┌──────────────────────┐   Disc-Image   ┌──────────────────────┐
 │ d3dc  (PC-Konverter) │ ─────────────▶ │ Engine (SH-4, KOS)   │
 │ Texturen, Modelle,   │  .cdi / .gdi / │ id Tech 4 Spiellogik │
 │ Karten, Sound, Decls,│  SD-Ordner     │ + neuer PVR-Renderer │
 │ Skripte vorkompiliert│                │ + AICA-Sound, Maple  │
 └──────────────────────┘                └──────────────────────┘
```

Warum ein Konverter? Auf der Konsole selbst können die Daten nicht
umgewandelt werden: Ein einziges Doom-3-Diffuse-Bild (1024² RGBA) ist schon
4 MB groß, also ein Viertel des RAMs. Jeder Nutzer lässt daher einmalig
`tools/d3dc` über **seine eigenen** Daten laufen. Weder das Repository noch
die erzeugten Images enthalten Daten von id Software, es sei denn, der Nutzer
erzeugt sie für sich selbst.

**Vollversion und Demo:** Der Konverter erkennt beides (`base/pak00x.pk4`
bzw. `demo/demo00.pk4`). Die Engine kennt wie dhewm3 beide Varianten
(`fs_game demo`). Die Demo ist das erste Meilenstein-Ziel, weil sie klein ist
und eine vollständige, spielbare Sequenz enthält.

## 3. Speicherbudget (16 MB Hauptspeicher)

**Messung in Flycast 2.7 mit Demo und Testhalle.** Nach 300 Durchläufen
meldet KOS 9.058.876 Bytes reservierten Heap, davon 8.859.028 Bytes belegt.
Mit 6.572.796 Bytes für Code, Daten und BSS bleiben rechnerisch höchstens
1.145.544 Bytes außerhalb dieser Bereiche. Davon gehen unter anderem
Ladeadresse, Ausrichtung und Kernel-Stack ab. Für die unten vorgesehenen
Kartendaten müssen daher weitere Speicherbereiche verkleinert werden.

Das Menü liest die GUI in 4-KiB-Blöcken und behält nur neun Einträge.
Für TGA-Dateien nutzt es einen Zeilenpuffer von 4 KiB und 2 KiB für
die ARGB4444-Konvertierung. Die vier Texturen benötigen zusammen
1.376.256 Bytes VRAM. Die Demo läuft damit ohne den vollständigen
Desktop-Fensterbaum. Auf echter Hardware steht der Test noch aus.

Die Tabelle zeigt das Zielbudget für den späteren Kartenbetrieb.

| Bereich | Budget | Maßnahmen |
|---|---|---|
| KOS + Engine-Code | 3,5 MB | Editor, Netzwerk, OpenGL, Tools entfernt; `-Os` für kalten Code. Gemessen: idlib = 0,54 MB (`-Os`) |
| Statische Engine-Daten, Decls | 1,5 MB | Decls vorab binär geparst, nur benutzte Einträge |
| Spielzustand (Entities, Skript-VM, Physik) | 3,0 MB | Kompakte Entity-Spawnargs, Skript-Bytecode vorkompiliert |
| Kartensegment: Kollision, AAS, Portale | 3,0 MB | Quantisierte Kollisionsmodelle, Segmentierung (s. u.) |
| Geometrie, die gerade sichtbar ist (Puffer) | 2,5 MB | Statische Weltgeometrie als PVR-fertige Strips, streamend pro Area |
| Animationen, Modelle | 1,5 MB | Weniger Bones, 15 Hz, quantisierte Quaternions |
| Reserve / Fragmentierung | 1,0 MB | Eigene Pool-Allokatoren statt `new` für Kleinobjekte |

**VRAM (8 MB):** Framebuffer 640×480×16 Bit doppelt (1,2 MB) + Tile-/Objektlisten
(~1 MB) → ca. 5,5 MB für Texturen. Bei VQ (≈1:8) reicht das für ~250
Texturen mit 256² auf einmal.

**Sound-RAM (2 MB):** ADPCM-Samples für Effekte, Musik und Sprache werden von
der Disc gestreamt.

## 3a. Messwerte aus der Doom-3-Demo

Gemessen mit `tools/d3dc` an der offiziellen Linux-Demo (v1.1.1286,
`demo00.pk4`, 1,07 GB entpackt, 3 Karten):

| Messung | Ergebnis |
|---|---|
| Materialien | 6.284 (die Demo enthält die Definitionen der Vollversion) |
| Davon tatsächlich vorhandene Bilder | 2.935, alle ohne Fehler konvertiert |
| Texturen gesamt, PVR VQ | 25 MB (Diffuse 18,8 / Bump 4,7 / Specular 1,3), Quelle ~670 MB |
| Weltgeometrie einer ganzen Karte im DC-Format | 1,5–2,7 MB (49k–97k Dreiecke) |
| Größte einzelne Area | 8.848 Dreiecke, 0,3 MB |
| Texturen einer Area **plus Portal-Nachbarn** | max. 3,1 MB, Median 1,4–1,7 MB |

Folgerungen:
* **Die Texturen passen:** Selbst die schlimmste Area samt Nachbarn braucht
  nur 3,1 MB, das Budget liegt bei ~5,5 MB VRAM. Streaming pro Area reicht,
  die Auflösung 256²/128² kann bleiben.
* **Die Render-Geometrie ist kein Problem:** Eine ganze Karte passt in
  2,7 MB. Ob segmentiert werden muss, entscheiden Kollision (`.cm`,
  37,6 MB Text für 42 Dateien), AAS und die Entities. Das wird als
  Nächstes gemessen.

### Kollision, KI und Entities (gemessen)

Strukturgrößen auf dem SH-4, gemessen mit `kos-c++`: `cm_vertex_t` 24 B,
`cm_edge_t` 36 B, `cm_polygon_t`/`cm_brush_t` 60 B, `aasArea_t` 64 B,
`idReachability` 52 B.

| Karte | Entities | Kollision original | Kollision kompakt (Welt + Inline) | KI (aas48) |
|---|---|---|---|---|
| mars_city1 | 1.969 | 5,3 MB | 1,9 MB (1,77 + 0,18) | 1,2 MB |
| mars_city2 | 2.494 | 9,3 MB | 3,5 MB (3,03 + 0,44) | 1,0 MB |
| mc_underground | 2.551 | 11,8 MB | 4,4 MB (3,43 + 0,93) | 0,8 MB |

Folgerungen:
* **Die Originalstrukturen sind unmöglich** (bis 11,8 MB). Der Konverter
  schreibt deshalb ein **kompaktes Kollisionsformat**: Float-Vertices,
  16-Bit-Indizes, gemeinsame Ebenentabelle, Bounds als int16. Das spart ~63 %.
* **Die KI-Daten passen unverändert.**
* **Die Weltkollision bestimmt die Segmentierung**, nicht die Grafik.

## 4. Kartensegmentierung (wichtigster Kompromiss)

Selbst die Xbox-Version (64 MB) musste die Karten teilen. Bei 16 MB zerlegt
der Konverter jede Karte entlang des Portalgraphen (`.proc`-Areas) in
**Segmente**. Die Schnitte liegen an Türen, Schleusen und Aufzügen, wo das
Original ohnehin Engstellen hat. Beim Übergang gibt es einen kurzen
Ladeschritt (in Flycast 2–6 s mit „LOADING“ im Bild; Ziel: < 3 s). Der
Entity-Zustand der verlassenen Segmente wird kompakt gesichert, sodass
Zurückgehen funktioniert.

`convert.py segments` plant das automatisch: Jedes Kollisionspolygon wird
über den BSP-Baum der `.proc` einer Area zugeordnet. Danach wird der
Portalgraph rekursiv in zusammenhängende Hälften ähnlicher Kosten geteilt.
Ergebnis für die Demo bei 2 MB Kollisionsbudget:

| Karte | Segmente | Kollision je Segment | Schnitt-Portale |
|---|---|---|---|
| mars_city1 | 1 | 1,6 MB | – |
| mars_city2 | 2 | 1,9 / 0,9 MB | 2 |
| mc_underground | 2 | 1,3 / 1,9 MB | 2 |

Offen: ~8 % der Kollisionsteile liegen vollständig im Solid und bekommen
noch keine Area. Sie sollen der nächstgelegenen Area zugeordnet werden.
Die Schnitte müssen außerdem noch auf spielerisch sinnvolle Portale
gelenkt werden (Türen statt offener Gänge).

### Karte laden: Messung mit `demo_mars_city1`

Gemessen mit dem Analyse-Build (`make -C dc analysis`, 32 Bit wie der SH-4,
`valgrind --tool=massif`). Bis zum Engine-Start stimmt er mit Flycast
überein (8,50 MB gegenüber 8,66 MB). Mit dem Engine-Overlay des Konverters
(`.proc`-Skelett, `.map` nur mit Entities):

| Stufe | Heap kumuliert |
|---|---|
| Engine gestartet | 8,5 MB |
| Render-Welt (`.proc`-Skelett: Areas, Portale, BSP) | 9,0 MB |
| `.map` (nur Entities) | 10,5 MB |
| Kollision (`.cm`, Text) | 17,3 MB |
| KI (`.aas48`) | 18,9 MB |
| Entities gespawnt | 64,1 MB |
| Medien, 10 Spielbilder | 72,6 MB |

Spitze 69 MB (vorher 89 MB), aufgeteilt nach Verursacher:

| Verursacher | MB | Weg |
|---|---|---|
| MD5-Animationen (`idMD5Anim::LoadAnim`) | 18,6 | quantisiertes Format, nur Animationen des Segments |
| Kollision (Datei, BSP, Optimierung) | ~8,3 | kompaktes Binärformat pro Segment |
| Statische Modelle und MD5-Meshes | ~6 | Engine-seitig nur Bounds/Gelenke, Geometrie im PVR-Pfad |
| GUIs im Level | ~3,5 | erst mit den PVR-GUI-Flächen (M5) |
| Bildbeschreibungen (`idImage`) | 2,4 | schlankere Einträge |
| Rest (Entities, Skripte, Decls) | ~30 | Segment lädt nur seine Entities |

Schon umgesetzt (nur im Dreamcast-Build):
* Engine-Overlay: `.proc` 12,7 → 0,3 MB, `.map` 5,1 → 0,4 MB. Die
  `.map` behält die Geometrie-Prüfsumme für `.cm`/`.aas` (`dc_geometryCRC`).
* Bilder werden beim Levelstart nicht mehr in die CPU geladen. Der PVR-Pfad
  bringt eigene VQ-Texturen mit.
* Videotexturen im Level erzeugen keinen RoQ-Decoder mehr (je ~1 MB).
* Das Vorladen der GUIs aus Entity-Definitionen entfällt. GUIs laden bei
  der ersten Benutzung.
* Silhouettenkanten und gespiegelte Vertices für Stencil-Schatten entfallen.
  Schatten entstehen im PVR-Pfad als Modifier Volumes.
* `newlib-malloc` statt idHeap (−150 KB Grundbedarf).

Folgerung: Auf dem Dreamcast bleiben nach dem Start nur ~0,7 MB Heap frei
(16 MB − 6,6 MB Image − 8,7 MB). Eine ganze Karte passt auch nach allen
Formatverbesserungen nicht. Segmente müssen deshalb neben der Kollision
auch **Entities und deren Medien** begrenzen, und der Grundbedarf
(Decls 3,4 MB, Skript-VM 3 MB) muss weiter sinken.

## 4a. Tricks der Xbox-Fassung

Vicarious Visions hat Doom 3 2005 auf die Xbox gebracht (64 MB, 733 MHz).
Technische Details sind kaum veröffentlicht. Belegt sind:

| Xbox-Fassung | Umsetzung hier |
|---|---|
| Karten geteilt, die Hölle in drei Karten | Segmente entlang des Portalgraphen (Abschnitt 4) |
| Einige Karten gekürzt oder leicht umgebaut | Konverter-Option: Areas abseits des Hauptwegs weglassen, Liste pro Karte |
| Niedriger aufgelöste Texturen | VQ, Fernstufe, höchstens 256² außer Ausnahmen |
| Deutlich heller als die PC-Fassung | Helligkeit beim Backen der Lightmaps anheben, Mindestumgebungslicht. Auf einem Röhrenfernseher ist das Original zu dunkel |
| Zwei-Spieler-Koop | Geteilter Bildschirm, im Hauptmenü unter MULTIPLAYER: `docs/TODO.md`, Abschnitt Koop |

Die Konsolenfassung von id selbst (Doom 3 BFG, GPL) zeigt weitere Mittel,
die zum Speicherproblem passen: vorab erzeugte Binärdateien statt Text
(Bilder, MD5-Meshes und -Animationen, Kollision) und kompakte Vertices.
Sie sind hier schon geplant: kompaktes Kollisionsformat, quantisierte
Animationen, vorkompilierte Skripte.

## 5. Renderer: Doom-3-Optik auf PowerVR2

Doom 3 rendert pro Licht: Tiefenpass, Stencil-Schatten, Interaktion
(Diffuse × Bump × Licht + Specular). Die Zuordnung auf den Dreamcast:

| Doom 3 | Dreamcast-Umsetzung |
|---|---|
| Statische Lichter | **Im Konverter gebacken:** Lightmaps (VQ) inkl. korrekter Schatten der Weltgeometrie, Normal-Maps fließen ins Backen ein |
| Animierte Lichter (flackern, pulsieren) | Pro Licht eigene Vertex-Farbebene, zur Laufzeit gewichtet addiert |
| **Taschenlampe**, Mündungsfeuer, bewegte Lichter | Echtes dynamisches Licht: Die CPU berechnet es pro Vertex, teilt große Dreiecke im Lichtkegel bei Bedarf und zeichnet sie mit ihrer Textur ein zweites Mal addierend darüber (`DrawLit`, höchstens 600 sichtbare Dreiecke). Relief: Der PVR schreibt die Helligkeit jedes Texels der Normal-Map in den Alpha-Kanal des Bildes (die Karte hinterlässt dort 0), das Licht wird danach damit multipliziert. Nur für ein Licht pro Bild und bis 350 Einheiten Entfernung. Nahe Figuren zeigen es genauso im Licht ihrer stärksten Lampe (`DrawFigures`) |
| Stencil-Schatten | **PVR-Modifier-Volumes**: Jede Figur besteht dafür aus bis zu 14 Quadern an ihren Knochen, die vom stärksten sichtbaren Licht weg verlängert werden (`DrawShadows`). Höchstens 6 Figuren im Umkreis von 900 Einheiten; der Schatten halbiert die Helligkeit. Dazu kommen höchstens 6 Gegenstände im Umkreis von 700 Einheiten (Türen, Kisten, Regale, Möbel), jeder aus bis zu 4 Quadern, die das Spiel beim ersten Anblick aus dem Modell misst |
| Specular | Vereinfacht: Glanz aus der Specular-Map in den Bump-Pass gefaltet; auf schwachen Flächen weggelassen |
| Transparenz, Partikel | Ordnungsunabhängige Transparenz des PVR (Hardware-Sortierung) |
| GUI-Flächen (Terminals, PDA) | Interaktiv wie im Original, gerendert in 256²-Textur mit reduzierter Rate |
| Post-Effekte (Hitze, Glas-Verzerrung) | Entfallen oder werden durch einfache Overlays ersetzt |

Die Tile-basierte Architektur des PVR erledigt Overdraw und Transparenz
kostenlos. Das Nadelöhr ist die **CPU** (Transformation, Skinning, Logik).
Ziel: **30 fps** bei 640×480, Spiellogik mit 30 Hz statt 60 Hz.

## 6. Daten-Konvertierung (tools/d3dc)

| Original | Dreamcast | Stand |
|---|---|---|
| TGA/DDS/JPG + Image-Programme | PVR VQ-Texturen (.dt), Normal-Maps im PVR-Bump-Format | **umgesetzt** |
| Materialien (.mtr) | Binäres Materialformat, nur nutzbare Stufen | Parser **umgesetzt** |
| .proc / .cm / .aas | Segmentierte Weltgeometrie, Lightmaps, quantisierte Kollision/AAS | offen |
| MD5mesh/anim, LWO, ASE | Dezimierte Meshes, 2 Bone-Einflüsse, 15 Hz Animationen | offen |
| OGG/WAV | AICA-ADPCM bis 22 kHz in `dcsound.bnk`; Klänge über 3 s als Stream | `d3dc/sounds.py` |
| .script | Vorkompilierter Bytecode (Host-Build des Engine-Compilers) | offen |
| Decls (.def, .sndshd, .skin, .prt, .af, .pda) | Binär, vorgeparst | offen |
| RoQ-Videos | Stark verkleinert oder Standbilder | offen |

## 7. Engine-Anpassungen (engine/neo)

- **Plattformschicht `dc/`:** KallistiOS statt SDL: Dateisystem (GD-ROM/SD),
  Maple-Eingabe (Controller, **Maus und Tastatur werden unterstützt**),
  Timer, Threads.
- **Renderer:** Das OpenGL-Backend fällt komplett weg. Das Frontend
  (Portal-Culling, Entity-/Licht-Verwaltung) bleibt und füttert ein neues
  PVR-Backend.
- **Sound:** Eigenes AICA-Backend (`engine/neo/sound/snd_dc.cpp`, `dc/sys/dc_sound.cpp`) statt OpenAL, mit Lautstärke- und
  Panning-Positionierung, ohne EAX.
- **Speicher:** Feste Pools, kein Heap-Wildwuchs, keine Laufzeit-Parser.
- **Gleitkomma:** `-m4-single-only` (Double wird zu Float). Zeitzähler werden
  auf Ganzzahl umgestellt, wo die Genauigkeit sonst nicht reicht.
- **Speicherstände:** Checkpoints an Segmentgrenzen, kompakt genug für die VMU.
  Freies Speichern auf SD-Karte.

## 8. Lizenz

Die Engine stammt aus dhewm3 (GPLv3, siehe `engine/COPYING.txt`). Damit steht
das gesamte Projekt unter GPLv3. KallistiOS (BSD-artige Lizenz) wird als
Bibliothek gelinkt.
