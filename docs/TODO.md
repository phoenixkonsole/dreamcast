# TODO

Offene Arbeiten am Port, nach Priorität. Stand: Dezember 2026.
Erledigtes und Messwerte stehen in [ROADMAP.md](ROADMAP.md),
[ARCHITEKTUR.md](ARCHITEKTUR.md) und [PERFORMANCE.md](PERFORMANCE.md).

🔴 hoch · 🟠 mittel · 🟢 niedrig

## Optimierungen

| Optimierung | Potenzial | Priorität | Stand |
|---|---|---|---|
| Offline berechnete Beleuchtung | Hoch | 🔴 | Prototyp: Vertex-Licht in den Testräumen (DCA3). Fehlt: Lichter der echten Karten backen, Normal-Maps einbeziehen, animierte Lichter als Ebenen |
| Sichtbarkeitsberechnung mittels PVS | Hoch | 🔴 | Prototyp: Raumsichtbarkeit (DCP3) im Viewer. Fehlt: PVS aus dem `.proc`-Portalgraphen echter Karten, Nutzung auch für KI und Entity-Updates |
| LOD für Modelle und Geometrie | Hoch | 🔴 | Prototyp: Geometrie-LOD für rechteckige Flächen und Textur-LOD für Portalräume. Fehlt: LOD für MD5-/LWO-Modelle, Übergänge ohne Springen |
| Komprimierte Skelettanimationen | Hoch | 🔴 | Prototyp: adaptive, zeitversetzte Posenraten. Fehlt: quantisiertes MD5-Animationsformat. Demo-Karte 1 lädt 18,6 MB Animationen, Ziel unter 2 MB pro Segment |
| ADPCM-Audio über AICA | Hoch | 🔴 | Nicht begonnen (`wav2adpcm` ist gebaut). Konverter für Sounds, AICA-Backend für `idSoundSystem`, Streaming für Sprache und Musik |
| Speicherpools gegen Fragmentierung | Mittel | 🟠 | Teilweise: blockweise Skriptanweisungen, newlib-malloc statt idHeap. Fehlt: Pool pro Segment, der beim Segmentwechsel komplett freigegeben wird |
| DMA-Streaming vom GD-ROM | Mittel | 🟠 | Teilweise: KOS-Lesethread mit Vorhersage für VQ-Panels. Fehlt: DMA-Lesen direkt in Zielpuffer, Segmentdaten im Hintergrund |
| Dynamische Renderauflösung | Mittel | 🟠 | Nicht begonnen. PVR-Ausgabe kleiner rendern und skalieren, wenn die Bildzeit über 33 ms steigt |
| SH-4-Assembler für kritische Routinen | Mittel | 🟠 | Teilweise: KOS-Intrinsics (`mat_trans`, `fipr`) in Kamera und Skinning. Fehlt: Store-Queue-Übergabe an den TA, Skinning- und Clipping-Schleifen in Assembler |

## Tricks der Xbox-Fassung

Belegt sind: Karten geteilt, Karten gekürzt, Texturen kleiner, Bild heller.
Details in [ARCHITEKTUR.md](ARCHITEKTUR.md#4a-tricks-der-xbox-fassung).

- 🔴 Karten teilen: siehe Segmente unter „Speicher“
- 🟠 Karten kürzen: Konverter-Liste pro Karte mit Areas, die entfallen
  (Nebenräume ohne Spielinhalt), inklusive ihrer Entities
- 🟠 Bild heller: Helligkeitsfaktor und Mindestumgebungslicht beim
  Lightmap-Backen, Gammakurve für Röhrenfernseher
- 🟢 Texturen kleiner: bereits über VQ und Fernstufen, Obergrenze pro
  Karte im Konverter einstellbar machen

## Speicher (Blocker für die erste Karte)

Nach dem Start sind 8,7 MB Heap belegt, frei sind nur ~0,7 MB.
Eine Karte braucht auf dem PC 69 MB Spitze (Analyse-Build).

- 🔴 Grundbedarf nach dem Start senken (8,3 MB, Ziel ≤ 6 MB)
  - Decl-Verwaltung (3,4 MB): Namen und Kopfdaten kompakter, Entity-Defs bei Bedarf
  - [x] Skript-VM 2,9 → 2,4 MB: Anweisungen mit 16-Bit-Slots statt Zeigern
    (20 → 12 Byte, 1,36 → 0,81 MB)
  - Skript-VM weiter: Variablendefinitionen (0,46 MB, 14.500 Stück) und
    ihre Namen kompakter, Typen (0,19 MB)
  - `idSmokeParticles` reserviert pauschal 640 KB
  - Blockcache der Disc belegt 128 KB, nach dem Laden verkleinerbar
- 🔴 Kompaktes Kollisionsformat (`.cm` 6,8 MB → ≤ 2 MB pro Segment) und Engine-Loader
- 🔴 Segmente begrenzen auch Entities, Animationen und Modelle
- 🔴 Segmentübergänge (Laden, Entity-Zustand sichern, Zurückgehen)
- 🟠 Engine-seitige Modelle nur mit Bounds und Gelenken (~6 MB), Geometrie im PVR-Pfad
- 🟠 Bildbeschreibungen (`idImage`, 2,4 MB) schlanker
- 🟠 AAS als Binärformat (1,7 MB Text)
- 🟢 ~8 % der Kollisionsteile ohne Area der nächsten Area zuordnen

## Ladezeit

Gemessen in Flycast bis zum Menü: 14 s (vorher 56 s).

`idFile` und minizip lasen über newlib-`FILE` in 1-KB-Stücken, KOS schickte
für jeden Sektor einen eigenen GD-ROM-Befehl (~120 KB/s in Flycast). Jetzt
laufen alle Lesezugriffe auf `/cd` über einen Blockcache
(`dc/sys/dc_discio.cpp`, 128 KB): ausgerichtete Ziele ab Sektorgrenze, damit
KOS per DMA mehrere Sektoren am Stück liest. Kleine verstreute Zugriffe
holen 4 KB, fortlaufende 32 KB. Bis zum Menü: 6,5 MB von der Disc für
5,9 MB Nutzdaten in 318 Lesevorgängen.

- [x] Skripte vorkompiliert (`convert.py scripts`): 21 s → 0,8 s
- [x] Ausgerichtetes Lesen für alle Dateien und pk4: Dateisystem 10 → 3 s,
  Decls 5 → 2 s, Menü 9 → 0,5 s
- 🟠 Auf echter Hardware messen (Flycast emuliert die Laufwerkszeiten nur
  ungefähr)
- 🟠 Disc-Index statt pk4-Verzeichnis (11.152 Einträge)

## Grafik

- 🔴 Konverter: `.proc` → Weltgeometrie pro Area für echte Karten (bisher Testräume)
- 🔴 Freie Kamera durch die erste Demo-Karte
- 🟠 Taschenlampe: Projektionstextur mit PVR-Bumpmapping
- 🟠 Modifier-Volume-Schatten für Figuren der echten Karten
- 🟢 Videotexturen (RoQ) im Level, derzeit stillgelegt

## Spiel

- 🔴 Spiellogik mit 30 Hz, Gegner-KI, Waffen auf echten Karten
- 🔴 MD5-Modelle konvertieren, CPU-Skinning für echte Figuren
- 🟠 Interaktive Konsole und Eingabe (Controller, Maus, Tastatur)
- 🟠 Interaktive GUI-Flächen und PDA
- 🟠 Speicherstände (VMU-Checkpoints, SD)

## Werkzeuge und Tests

- 🟠 Kartentest erst grün, wenn eine Karte in den Speicher passt (`test-flycast.sh --map`)
- 🟢 Disc-Image für echte Hardware (CDI für CD-R, GDI für GDEMU/MODE)
- 🟢 Alle Karten der Vollversion segmentieren und testen

Testdauer in Flycast: ohne Disc 2 s, Demo-Menü ~21 s, Karte ~17 s.
Das Skript beendet Flycast, sobald Erfolg oder Fehler im Log steht.
