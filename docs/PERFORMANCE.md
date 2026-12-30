# Performance der PowerVR-Vorschau

Flycast 2.7, 16 MiB emulierter RAM, 640 × 480, Mesa llvmpipe, KOS und
SH-4 GCC 15.2.0. Die Zeit kommt aus der emulierten KOS-Uhr. Die Werte
beschreiben die Engine-Schleife in Flycast. Sie sagen weder aus, wie schnell
der Host emuliert, noch wie viele Bilder echte Hardware ausgibt.

## Clipping (Stand fa5a898)

| Szene | Verfahren | Bilder | FPS | Ø Bild ms | P95 ms | Maximum ms | Ø Renderbefehle ms |
|---|---|---:|---:|---:|---:|---:|---:|
| Menü | unverändert | 90 | 59,85 | 16,709 | 17,219 | 19,197 | 5,128 |
| Halle | Referenz | 180 | 59,85 | 16,709 | 16,699 | 19,197 | 8,528 |
| Halle | optimiert | 180 | 59,95 | 16,682 | 17,641 | 19,468 | 5,837 |
| Frachtbucht | Referenz | 180 | 59,76 | 16,733 | 17,669 | 19,184 | 6,740 |
| Frachtbucht | optimiert | 180 | 59,85 | 16,709 | 17,838 | 19,201 | 4,781 |

Jeder Durchlauf überspringt 15 Aufwärmbilder und misst 90 Bilder an der
Startposition. Die beiden Räume werden je zweimal mit umgekehrter Reihenfolge
verglichen. P95 ist der höhere der beiden Einzelwerte. Die Bildzeit umfasst
`common->Frame()` und die Menü- oder Raumdarstellung einschließlich Wartezeiten.
Die letzte Spalte misst die Zeit nach `pvr_wait_ready()` bis zur Rückkehr aus
der Darstellung, einschließlich möglicher Unterbrechungen. Sie erfasst keine
asynchrone GPU-Laufzeit. Ladezeiten und Raumwechsel sind ausgeschlossen.

Die neue Prüfung verwirft Dreiecke vollständig außerhalb einer gemeinsamen
Sichtfeldebene und überspringt Ebenen, vor denen alle drei Eckpunkte liegen.
Die Zeit für Renderbefehle sinkt um 31,6 % bzw. 29,1 %. Das schafft Zeit
innerhalb eines Bildes. Die Bildrate bleibt um 60 FPS und die P95-Werte
verbessern sich nicht. Für ein Aufwärmbild je Durchlauf stimmen die
Prüfsummen des Vertexstroms überein (Halle 1a9e427f, Bucht 69cb468f).
Bewegte Kameras, Gegner und vollständige Spielkarten sind nicht abgedeckt.

## Gebündelte PowerVR-Übergabe

Der Benchmark in 1bfdfdc nutzt in beiden Modi die optimierte Sichtfeldprüfung.
`base` leert den Puffer nach jedem Vertex, `fast` nach 48 Vertices und am
Raumende. Die 48 Einträge belegen 1.536 Byte auf dem Stack zuzüglich
Zähler und Ausrichtung. Im normalen Spiel ist die Bündelung aktiv.

| Szene | Modus | Bilder | FPS | Ø Bild ms | P95 ms | Maximum ms | Ø Renderbefehle ms |
|---|---|---:|---:|---:|---:|---:|---:|
| Menü | unverändert | 90 | 59,85 | 16,709 | 17,125 | 19,197 | 5,119 |
| Halle | base | 180 | 59,85 | 16,709 | 16,699 | 19,197 | 5,507 |
| Halle | fast | 180 | 59,95 | 16,682 | 17,494 | 19,189 | 5,156 |
| Frachtbucht | base | 180 | 59,76 | 16,733 | 17,429 | 19,185 | 4,516 |
| Frachtbucht | fast | 180 | 59,85 | 16,709 | 16,943 | 19,200 | 4,214 |

Bei 479 bzw. 360 Dreiecken sinkt die Zahl der Aufrufe von `pvr_prim` für
Vertices von 1.437 auf 30 bzw. von 1.080 auf 23 pro Bild. Die gemessene
Zeit für Renderbefehle sinkt im selben Build um 6,4 % bzw. 6,7 %.
Das P95 steigt in der Halle und sinkt in der Frachtbucht. Die Prüfsummen
der Aufwärmbilder entsprechen in beiden Modi den Werten aus dem Clipping-Test.

## Gemeinsame Eckpunkte und Farbwerte

Beide Modi bündeln die PowerVR-Übergabe. Im Modus `base` berechnet die CPU
die Projektionsachse pro Dreieck und Bild, transformiert alle Eckpunkte
einzeln und begrenzt die Farbkanäle mit `fminf`. Im Modus `fast` wird die
Achse beim Laden bestimmt. Die Metadaten passen in das bisher ungenutzte
Alpha-Byte der opaken Flächen. Das Dateiformat bleibt unverändert.

Bei identischen Positionen und passender Projektion übernimmt das folgende
Dreieck zwei bereits transformierte Eckpunkte samt Licht, UV-Koordinaten
und Sichtfeldmasken. Das trifft in der Halle auf 312 von 624 Dreiecken zu,
in der Bucht auf 242 von 484. So entfallen jeweils ein Drittel der
Transformationen. Die Farbbegrenzung verwendet einen direkten Vergleich.

Der temporäre Upload-Puffer für die 64 × 64 große RGB565-Textur schrumpft
von 8.192 auf 512 Byte (vier Zeilen pro Aufruf). Die Textur belegt weiter
8.192 Byte im Videospeicher. Die Messung schließt den Upload beim Laden aus.

| Szene | Modus | Bilder | FPS | Ø Bild ms | P95 ms | Maximum ms | Ø Renderbefehle ms |
|---|---|---:|---:|---:|---:|---:|---:|
| Menü | unverändert | 90 | 59,85 | 16,709 | 17,231 | 19,197 | 5,129 |
| Halle | base | 180 | 59,85 | 16,709 | 17,374 | 19,197 | 5,445 |
| Halle | fast | 180 | 59,95 | 16,681 | 16,698 | 19,198 | 3,529 |
| Frachtbucht | base | 180 | 59,76 | 16,733 | 17,474 | 19,185 | 4,462 |
| Frachtbucht | fast | 180 | 59,85 | 16,709 | 17,154 | 19,201 | 3,007 |

Im selben Build sinkt die Zeit für Renderbefehle um 35,2 % bzw. 32,6 %.
Ohne die vereinfachte Farbbegrenzung lag der Vorteil im separaten Test
bei nur 1,0 % bzw. 1,5 %. Die maximale Bildzeit bleibt bei rund 19,2 ms.
Die Vertex-Prüfsummen stimmen mit den früheren Messungen überein.

## Compiler-Optimierung und Sichtfeld

Für den Raumrenderer setzt der Standardbuild zusätzlich `-O3`. Alle
anderen Module behalten `-Os`. Zum Vergleich mit der bisherigen
Größenoptimierung kann man `make -C dc AREA_OPT=-Os flycast` verwenden.
Bei einem Wechsel der Flags vorher `touch dc/sys/dc_area.cpp` ausführen,
damit Make das Objekt neu baut.

Die folgende Tabelle vergleicht den Modus `fast` aus getrennten Builds.
Jeder Wert für Renderbefehle ist der Mittelwert aus 180 Bildern je Raum.
P95 bezeichnet wieder den höheren der beiden Einzelwerte. Die Spalte
`text` stammt von `sh-elf-size` für die gesamte ELF-Datei.

| Build | text (Byte) | Halle ms | Bucht ms | P95 Halle ms | P95 Bucht ms |
|---|---:|---:|---:|---:|---:|
| 7cadc37 mit -Os | 3.746.656 | 3,529 | 3,007 | 16,698 | 17,154 |
| Nur Raumrenderer mit -O3 | 3.752.048 | 2,850 | 2,513 | 16,698 | 17,250 |
| -O3 und spätere Lichtberechnung (Versuch) | 3.751.792 | 2,895 | 2,535 | 16,697 | 17,331 |

Die gewählte Variante mit `-O3` spart gegenüber 7cadc37 rund 19,2 % bzw.
16,4 % der Zeit für Renderbefehle und benötigt 5.392 Byte mehr Code.
Die Größen von `data` und `bss` bleiben gleich. Die Bildrate beträgt
59,95 bzw. 59,85 FPS. Die Prüfsummen der Aufwärmbilder bleiben gleich.
Beim Versuch wurden Beleuchtung und UV-Koordinaten erst nach der
Sichtfeldprüfung berechnet. Dafür zeigte sich in keinem der beiden Räume
ein zusätzlicher Vorteil, daher bleibt die bisherige Reihenfolge erhalten.

## Wiederholen

1. Beide Testräume gemäß README erzeugen und mit dem aktuellen Build und
   den lokalen Demo-Daten ins Disc-Image aufnehmen. Zusätzlich eine leere
   Datei `bench.flag` im Stammverzeichnis der Disc anlegen.
2. Ohne Controller-Eingaben starten. Unter Linux kann das vorhandene Skript
   die serielle Ausgabe speichern.
   ```sh
   FLYCAST=/pfad/zu/flycast scripts/test-flycast.sh --demo /pfad/test.gdi /tmp/bench.log
   python3 scripts/benchmark.py /tmp/bench.log
   ```
3. Die Auswertung erwartet genau eine vollständige Messreihe. Für den
   normalen Menüstart das Image ohne `bench.flag` erzeugen.

## Wiederverwendung fertiger PowerVR-Eckpunkte

Bei übereinstimmender Projektion, Position und RGB-Farbe kann ein
Nachbardreieck zwei fertige Eckpunkte übernehmen. Das gilt nur, wenn beide
Dreiecke vollständig im Sichtfeld liegen. Der zweite übernommene Eckpunkt
verliert die Endmarkierung. Auch nach einer Übergabe bleiben die letzten drei
Einträge im Puffer bis zur nächsten Überschreibung lesbar. Die Prüfsumme
wird beim Übergeben des gesamten Puffers gebildet und umfasst beide Pfade.

Vergleich des Modus `fast` mit dem vorherigen -O3-Build in Flycast,
je 180 Messbilder pro Raum und Build.

| Raum | Renderbefehle vorher ms | jetzt ms | Ersparnis | FPS jetzt | P95 jetzt ms |
|---|---:|---:|---:|---:|---:|
| Halle | 2,850 | 2,635 | 7,5 % | 59,95 | 16,699 |
| Frachtbucht | 2,513 | 2,389 | 4,9 % | 59,75 | 16,698 |

Die Bildrate steigt dabei nicht. Die Größe von `text` nimmt um 516 Byte
zu, `data` und `bss` bleiben gleich. Die beiden Vertex-Prüfsummen bleiben
1a9e427f und 69cb468f. Ein zusätzlicher Host-Vergleich mit e3085ce ergab
für 600 Kameraansichten bytegleiche Ausgaben. Separate Tests mit 15, 16,
17, 31, 32, 33 und 2.400 zusammenhängenden Dreiecken prüften den Übergang
über die Puffergrenzen gegen die Einzelberechnung.

## Beleuchtung und Farbumwandlung auf dem SH-4

Selbstleuchtende Flächen verwenden direkt ihre konstanten UV- und
Lichtwerte. Die RGB-Umwandlung nutzt vor der Multiplikation und nach
der Begrenzung auf 255 vorzeichenbehaftete Ganzzahlen. Für das Packen
der Farbkanäle wird wieder in einen vorzeichenlosen Wert umgewandelt.

Vergleich des Modus `fast` in Flycast mit jeweils 180 Messbildern pro Raum.
Alle Zeiten beziehen sich auf die Renderbefehle in Millisekunden.

| Raum | fe53b51 | Lichtpuffer (Versuch) | Direkte Umwandlung und Leuchtflächen | Ersparnis gegenüber fe53b51 |
|---|---:|---:|---:|---:|
| Halle | 2,635 | 2,617 | 2,506 | 4,9 % |
| Frachtbucht | 2,389 | 2,374 | 2,273 | 4,9 % |

Der Versuch mit einem Lichtpuffer benötigte zusätzlich 3.936 bzw. 3.392
Byte RAM. Die gewählte Variante kommt ohne diesen Puffer aus und reduziert
`text` um 1.144 Byte. Die Vertex-Prüfsummen bleiben unverändert. Die
Bildraten liegen bei 59,95 bzw. 59,85 FPS. Das P95 der gesamten Bildzeit
bleibt in der Halle nahezu gleich (16,697 ms) und steigt in der Bucht
von 16,698 auf 16,844 ms.

## Sichtfeldprüfung für Dreiecksgruppen

Beim Laden erhält jede Gruppe aus bis zu acht aufeinanderfolgenden
Dreiecken einen achsenparallelen Begrenzungsquader. Nur wenn der ganze
Quader außerhalb einer gemeinsamen Sichtfeldebene liegt, überspringt der
Renderer die Gruppe. Die erste Fläche jeder Gruppe berechnet alle Eckpunkte
selbst, damit sie keine Werte einer verworfenen Gruppe übernimmt. Die
Reihenfolge der Dreiecke und das Dateiformat bleiben erhalten.

Die 300 Quader belegen zusammen 7.200 Byte statischen RAM. Der Code wächst
um 996 Byte. Das Limit von 2.400 Dreiecken pro Raum bleibt bestehen.
Die Wirkung hängt davon ab, wie nah aufeinanderfolgende Flächen räumlich
beieinanderliegen. Verdeckung durch Wände wird nicht geprüft.

Vergleich mit 62b1352 im Modus `fast` am festen Startpunkt in Flycast.
Je Raum und Build wurden 180 Bilder gemessen.

| Raum | Vor Transformation verworfen | Renderbefehle vorher ms | jetzt ms | FPS jetzt | P95 Bild ms |
|---|---:|---:|---:|---:|---:|
| Halle | 96 von 624 | 2,506 | 2,437 | 59,95 | 16,699 |
| Frachtbucht | 80 von 484 | 2,273 | 2,215 | 59,75 | 16,698 |

Die Vertex-Prüfsummen bleiben 1a9e427f und 69cb468f. Ein separater
Host-Vergleich mit je 200 wechselnden Kamerapositionen pro Raum und 200
weiteren Ansichten eines synthetischen Testmodells lieferte bytegleiche
Ausgaben. In den beiden Räumen entfielen dabei 60.736 von 124.800 bzw.
42.900 von 96.800 Dreiecken vor der Transformation. Diese Anteile sind
keine Zeitmessungen.

Der Host-Test prüft die Sichtfeldgrenzen und 50.000 zufällige Quader.
Für jeden abgewiesenen Quader müssen alle acht Ecken außerhalb derselben
Ebene liegen.

```sh
c++ -std=c++11 -O3 dc/tests/visibility.cpp -o /tmp/dc-visibility
/tmp/dc-visibility
```

## Bewegte Kamera mit Kollision in fünf Portalräumen

Der eigenständige Viewer in Flycast durchläuft beide Wege des DCP2-Tests
jeweils hin und zurück. Nach zehn Aufwärmbildern misst die KOS-Uhr 645
Bildintervalle inklusive Kollision, Streaming und Wartezeiten. Die Messung
beginnt nach dem Start des Viewers und umfasst alle zwölf Raumwechsel.

| Bilder | Zeit gesamt | FPS | Mittel ms | P95 ms | Maximum ms |
|---:|---:|---:|---:|---:|---:|
| 645 | 10,837434 s | 59,52 | 16,802 | 18,834 | 52,644 |

Die längste Bildzeit übersteigt drei Intervalle bei 60 Hz. Die Messung
trennt die Ursachen dieser Verzögerung nicht auf. Die Werte gelten für
die fünf selbst erstellten Räume im Emulator. Die früheren Messungen am
festen Startpunkt im Hauptprogramm sind damit nicht direkt vergleichbar.
Zum Wiederholen die [Viewer-Anleitung](../dc/viewer/README.md) verwenden.

## Schwerkraft und Wiederverwendung geladener Räume

Der Viewer zählt pro Bild, ob mindestens ein Raum geöffnet oder ein Block
mit Dreiecken gelesen wurde. Diese Zählung umfasst keine separaten
Laufwerkszeiten. Die ersten zehn Bilder einschließlich eines Teils der
anfänglichen Ladevorgänge liegen außerhalb der Messung.

| Rundgang (645 Bilder) | FPS | Mittel ms | P95 ms | Maximum ms | Bilder mit Raumzugriff |
|---|---:|---:|---:|---:|---:|
| Flach, bisheriger Code mit Messung | 59,52 | 16,802 | 18,834 | 52,644 | 37 |
| Flach, neue Physik und Cache | 59,79 | 16,725 | 16,775 | 21,368 | 1 |
| Mit Treppe und Sprung | 59,79 | 16,724 | 16,861 | 21,370 | 1 |

Beim bisherigen Rundgang war Bild 330 mit Raumzugriff das langsamste.
Das Maximum ohne Raumzugriff betrug 19,194 ms. Im neuen flachen Lauf
betrug die längste Bildzeit mit Raumzugriff 19,601 ms. Der langsamste
Frame lag bei Bild 631 ohne Raumzugriff. Alle drei Durchläufe absolvierten
zwölf Raumwechsel. Auf der Treppenstrecke stieg die Augenposition um
24 Einheiten, der Sprung erreichte 30,22 Einheiten und der Lauf endete
wieder auf der Ausgangshöhe.

Im fünf Räume umfassenden Test passten alle Räume in die sechs vorhandenen
Plätze. Die Zahl der Dateiöffnungen für Raumgeometrie sank über den
gesamten flachen Durchlauf von 15 auf 5. Maximal 64 KiB für unsichtbare
Räume zählen zum bestehenden Geometriebudget. Bei größeren Karten und auf
echter Hardware können die synchronen Lesezugriffe weiterhin länger dauern.

## SH-4, VQ und Modifier-Volumes

Die Testszene verwendet die native PVR-API. Die Kamera lädt einmal pro
Bild die Rotationsmatrix in XMTRX. Die perspektivische Division bleibt
hinter dem Clipping. Auf dem SH-4 führen FTRV und FIPR die Transformation
und Gewichtung der Testfigur aus. Die PowerVR2 erhält fertige Eckpunkte.

| Flycast, 645 Intervalle | FPS | Mittel ms | P95 ms | Maximum ms |
|---|---:|---:|---:|---:|
| Flache Strecke mit FTRV | 59,79 | 16,725 | 16,779 | 21,369 |
| Treppe, Sprung, VQ, Testfigur und Schatten | 59,79 | 16,724 | 16,859 | 21,382 |

Das Bildintervall umfasst die Wartezeit auf die PVR. Aus der nahezu
gleichen Bildrate lässt sich kein isolierter FTRV-Geschwindigkeitsgewinn
ableiten. Der VQ-Test belegt für ein Panel 3.072 statt 8.192 Byte VRAM
(2.048 Byte Codebuch und 1.024 Indizes). Die Testdatei mit verkürztem
Codebuch ist 1.408 Byte groß. Die Ersparnis gilt nur für die Textur.
Die Modifier-Liste beansprucht zusätzlich Speicher für ihre Tile-Bins.

Beim separaten Pixeltest mit feststehender Kamera und Pose wurden 4.636
von 307.200 Pixeln durch das Modifier-Volumen verändert. Alle 4.636 wurden
dunkler. Die [Viewer-Anleitung](../dc/viewer/README.md) beschreibt den Test.

### Taktung des vollständigen Engine-Builds

Die Dreamcast-Anpassungen setzen 60 Spielticks pro Sekunde voraus.
Die Spielersteuerung und die Spieluhr behalten ihre bisherige Taktung.

* Ungebundene einzelne `idMoveable`-Objekte mit `idPhysics_RigidBody`
  sammeln die verstrichenen Millisekunden über zwei Ticks. Spieler,
  Physikteams und Geschosse verwenden weiter die bisherige Simulation.
* Automatisch geplante Aufrufe von `idThread::Event_Execute` werden im
  aktiven Spiel auf gerade Ticks verschoben. Direkte Interpreteraufrufe
  und manuell gesteuerte Threads bleiben synchron.
* Die KI-Skriptentscheidung läuft regulär alle vier Ticks, oberhalb
  von 1.024 Einheiten Entfernung alle zwölf Ticks. Treffer und Filmsequenzen
  umgehen die Drosselung. Die Animationszustände dieser KI werden regulär
  alle zwei Ticks bedient. Das ist keine Drosselung der gesamten KI.

Diese Hooks wurden für SH-4 kompiliert. Der Host-Test prüft die Teilung
und die Zeitsumme. Der Viewer besitzt keine vollständige idTech-Spielwelt,
daher liefern seine Messwerte keine Aussage zur tatsächlichen Last oder
Spiellogik von Physik, Skript-VM und KI in einer vollständigen Mission.

Der vollständige Engine-Benchmark ohne `panel.dt` bestätigte die
RGB565-Rückfallvariante mit 8.192 Byte und beide bisherigen Vertex-Prüfsummen.
Im Modus `fast` lagen die Renderbefehle der Halle bei 2,473 ms, die der
Bucht bei 2,224 ms. Der frühere Lauf d43d707 lag bei 2,414 bzw. 2,191 ms.
Auch P95 stieg von 16,698 bzw. 16,783 auf 17,555 bzw. 17,526 ms.
Die Builds unterscheiden sich in weiteren Punkten. Ein isolierter
Geschwindigkeitsvorteil der neuen Matrixberechnung ist damit nicht belegt.

### VQ-Panel mit Mipmaps im Viewer

Die Tabelle zeigt die angeforderten VRAM-Bytes einschließlich des
2.048-Byte-Codebuchs und der Ausrichtung auf 32 Byte. Für alle acht
Varianten wurden Dateien aus KOS pvrtex mit dem Host-Lader geprüft.
Der Upload verwendet einen festen 1.024-Byte-Puffer, vorher 3.072 Byte.

| Kantenlänge | ohne Mipmaps | mit Mipmaps |
|---:|---:|---:|
| 64 | 3.072 | 3.424 |
| 128 | 6.144 | 7.520 |
| 256 | 18.432 | 23.904 |
| 512 | 67.584 | 89.440 |

Bei 256×256 mit Mipmaps benötigt RGB565 rechnerisch 174.762 Byte
reine Texeldaten. Die VQ-Anforderung liegt rund 86,3 % darunter.
Das Testmuster ist eine Vergrößerung des 64×64-Panels.

Flycast meldete für 256×256 mit Mipmaps auf der automatischen Route
mit Treppe, Sprung und Testziel über 645 Frames 59,79 FPS, P95
16,862 ms und maximal 20,791 ms. Beim vorherigen 64×64-Panel ohne
Mipmaps waren es 59,79 FPS, P95 16,859 ms und maximal 21,382 ms.
Die Einzelmessungen zeigen keinen belastbaren Geschwindigkeitsgewinn.
Sie erfassen weder die Startzeit noch die Leistung auf echter Hardware.

Im separaten Flycast-Bildvergleich mit 128×128 und Mipmaps wurden
7.520 Byte angefordert. Das Modifier Volume verdunkelte 4.639 Pixel.

### Raumabhängiger Texturcache

Die fünf Räume der verzweigten Teststrecke haben jetzt jeweils ein eigenes
eingefärbtes 256×256-VQ-Panel mit Mipmaps. Der Cache belegte maximal
95.616 von 98.304 Byte. Zusammen mit der separaten Ersatztextur von
23.904 Byte ergibt das 119.520 Byte angeforderten Texturspeicher ohne
Allocator-Overhead. Auf der Route bis zur Abschlussmeldung erfasste der
Prüfer acht abgeschlossene Ladevorgänge und vier Verdrängungen.

| Flycast, 645 Frames | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Gemeinsames Panel | 59,79 | 16,862 | 20,791 |
| Fünf Raumtexturen plus gemeinsames Panel | 59,78 | 18,607 | 35,295 |

Die 39 Bilder mit Lesezugriffen umfassen Geometrie und Texturen. Das
langsamste Bild (380) fiel in diese Gruppe. Ohne Lesezugriffe lag das
Maximum bei 20,642 ms. Die Begrenzung auf 4 KiB Upload pro Bild begrenzt
die Dauer synchroner Dateizugriffe und der PVR-Wartezeit nicht. Die
Messung gilt für den Viewer in Flycast mit Software-Rendering. Die
Latenz eines echten GD-ROM-Laufwerks wurde nicht gemessen.

### Asynchrones Laden und Vorhersage

Ein KOS-Thread liest jeweils ein Raum-Panel und prüft das VQ-Format.
Die Bewegung zum nächsten offenen Portal hat nach dem aktuellen Raum
Vorrang. Der Renderer prüft nach dem Lesen erneut, ob die Textur noch
gebraucht wird. Pro Bild lädt er bis zu 4 KiB in den VRAM. Die 96 KiB
Cache-Budget bleiben unverändert. Im Hauptspeicher kommen 32 KiB
Thread-Stack und ein temporäres Panel hinzu (23.904 Byte auf der
Standardstrecke, bis zu 89.440 Byte bei 512×512 mit Mipmaps).

Flycast, jeweils 645 Bilder auf derselben Route mit fünf 256×256-Panels
und Mipmaps. Die beiden Zwischenvarianten dienen dem Vergleich.

| Variante | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Synchron, bisheriger Stand | 59,78 | 18,607 | 35,295 |
| Hintergrundthread mit Pausen nach 4 KiB | 59,79 | 17,326 | 35,303 |
| Hintergrundthread mit 4 KiB Dateipuffer | 59,81 | 17,358 | 35,355 |
| Hintergrundthread mit Standardpuffer, final | 59,82 | 17,154 | 32,596 |

Der Wiederholungslauf mit Standardpuffer ergab dieselben Werte. Bis zum
Ende der Route gab es sieben abgeschlossene Ladevorgänge und drei
Verdrängungen. Das Maximum von 95.616 Byte blieb unverändert. Der
Zähler `read_frames` erfasst jetzt auch Bilder mit ausstehendem
Texturauftrag und ist daher mit den alten Lesezahlen nur bedingt
vergleichbar. Bild 367 dauerte 32,596 ms. Geometriezugriffe und das
Warten auf den PVR beim Freigeben bleiben synchron. Die Messung
erlaubt keine Aussage zur tatsächlichen GD-ROM-Latenz.

Im zweiten Test ersetzte ein 512×512-Panel ohne Mipmaps die Textur
von Raum 4 (67.584 Byte). Bei allen sechs Vorhersagen war das Panel
vor dem Betreten bereit, in der Reihenfolge 4, 1, 0, 4, 2, 0. Die
elf Ladevorgänge und acht Verdrängungen ergaben 59,73 FPS, P95
18,842 ms und maximal 37,083 ms. Der Spitzenbedarf des Raumcaches
blieb bei 95.616 Byte. Die Befehle für beide Läufe stehen in
`dc/viewer/README.md`.

### Gemeinsamer Lesethread und verzögerte PVR-Freigabe

Der vorhandene KOS-Thread lädt nun auch die Raumgeometrie nach dem
Start. Er prüft das Mesh und berechnet die Begrenzungsboxen in einem
der sechs Raumplätze. Der Renderer übernimmt die fertigen Daten ohne
eine zweite Kopie. Der Texturleser verwendet einen ausgerichteten
4-KiB-Dateipuffer auf demselben Stack.

Im laufenden Cache wartet der Renderer beim Verdrängen nicht mehr
explizit auf das Ende des vorherigen Renderdurchgangs. War eine Textur
im letzten Bild gebunden, setzt der Renderer ihre Nutzung ein Bild aus
und prüft den Bedarf erneut. Die reguläre Synchronisation am Szenenanfang
und die Prüfung beim Schließen bleiben erhalten.

Flycast, jeweils 645 Bilder. Die Standardroute verwendet fünf 256×256-
Panels mit Mipmaps. Im Belastungstest ersetzt eine 512×512-Textur ohne
Mipmaps das Panel von Raum 4.

| Test | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard vor der Änderung | 59,82 | 17,154 | 32,596 |
| Standard mit gemeinsamem Lesethread und verzögerter Freigabe | 59,79 | 17,832 | 22,807 |
| Belastungstest vor der Änderung | 59,73 | 18,842 | 37,083 |
| Belastungstest mit gemeinsamem Lesethread und verzögerter Freigabe | 59,79 | 18,690 | 23,214 |

Die längste Bildzeit sank in diesen Läufen um rund 30 bzw. 37 Prozent.
P95 stieg auf der Standardroute um 0,678 ms. Die Standardroute hatte
sechs Texturladevorgänge, zwei Verdrängungen und eine verzögerte
Freigabe. Unter Last waren es zehn, sieben und zwei. Alle sechs
vorhergesagten Panels waren vor dem Betreten bereit. Der Spitzenbedarf
des Raumtexturcaches blieb bei 95.616 Byte. Die Messung erfasst die
Änderungen zusammen und gilt für den Viewer im Emulator.

### Indizierte Raumgeometrie mit 16-Bit-Koordinaten

Der optionale Export mit `--indexed` speichert die 964 Dreiecke der
Teststrecke mit 580 raumweise eindeutigen Positionen. Auf dem Raster
von 1/16 Einheit stimmen die zurückgerechneten Koordinaten und Farben
dieser Strecke bytegenau mit DCA1 überein. Das gilt auch für die
Reihenfolge der Eckpunkte. Bei anderen Karten kann die Rundung bis zu
1/32 Einheit pro Achse betragen.

| Fünf Räume | DCA1 | DCA2 | Ersparnis |
|---|---:|---:|---:|
| Raumdateien einschließlich Header | 38.600 B | 13.240 B | 65,7 % |
| Geometrie im RAM | 38.560 B | 13.120 B | 66,0 % |
| Geometrie mit Begrenzungsboxen | 41.512 B | 16.072 B | 61,3 % |

Die fünf im Viewer protokollierten Allokationen einschließlich Boxen
betrugen 3.684, 2.704, 2.316, 3.772 und 3.596 Byte. Die Zahlen schließen
Allocator-Overhead und Stack aus. Die statische Größe des Viewer-ELF
(text + data + bss) stieg von 448.084 auf 452.324 Byte. Das ergibt bei
fünf geladenen Räumen rechnerisch 21.200 Byte Ersparnis nach Abzug
des zusätzlichen Codes und der statischen Daten. Beim Vorbereiten
der Geometrie belegt eine Gruppe von acht Dreiecken temporär 320 Byte.

| Flycast, 645 Bilder | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard DCA1 | 59,79 | 17,832 | 22,807 |
| Standard DCA2 | 59,81 | 18,479 | 21,091 |
| Belastungstest DCA1 | 59,79 | 18,690 | 23,214 |
| Belastungstest DCA2 | 59,81 | 18,694 | 23,272 |

Beide Läufe bestätigten die Raumfolge, Türereignisse, Treppenhöhe
(24,00), Sprunghöhe (30,22) und Landung (0,00). Im Belastungstest
waren alle sechs vorhergesagten Panels rechtzeitig verfügbar. Aus den
Einzelmessungen ergibt sich kein allgemeiner Geschwindigkeitsgewinn.

### Cache für transformierte DCA2-Eckpunkte

Der Renderer verwendet 64 Einträge à 32 Byte für Weltposition,
Kameraposition, Lichtwert und Schlüssel. Der Cache gilt jeweils für
einen Raum und eine Ansicht. Bei einer Kollision berechnet der SH-4
den verdrängten Eckpunkt bei Bedarf erneut. Die statische BSS-Größe
steigt einschließlich Zähler und Ausrichtung um 2.080 Byte. Die
Codegröße des Viewers steigt um 2.716 Byte.

Der separate SH-4-Test verglich in Flycast 32 Ansichten jedes der fünf
Räume. Beide Pfade nutzten die bisherige Wiederverwendung benachbarter
Dreiecke. Alle 691.200 erfassten Vertex-Bytes stimmten überein.

| 160 Ansichten insgesamt | Ohne Cache | Mit Cache |
|---|---:|---:|
| Kameratransformationen | 35.652 | 13.886 |
| Geometrieberechnung einschließlich Kopie in RAM | 73,623 ms | 70,055 ms |

Die Zahl der Transformationen sank um 61,1 %, die gemessene Zeit um
4,8 %. Der Vergleich erfasst weder die Übergabe an den Tile Accelerator
noch die Wartezeit auf die Bildausgabe. Der Testcode und seine beiden
Vergleichspuffer sind nur im separaten Prüfprogramm enthalten.

| Flycast, 645 Bilder | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard vorher | 59,81 | 18,479 | 21,091 |
| Standard mit Cache | 59,81 | 18,477 | 21,128 |
| Belastungstest vorher | 59,81 | 18,694 | 23,272 |
| Belastungstest mit Cache | 59,81 | 18,696 | 23,271 |

Die Bildzeiten auf beiden Strecken blieben praktisch gleich. Die
Messungen gelten für die synthetischen Testdaten im Emulator.

### Triangle Strips für die PowerVR

Zwei passende Dreiecke ABC und ACD benötigen als Strip B, C, A, D vier
statt sechs Vertices. Der Renderer verbindet nur Flächen mit passender
Projektion und Farbe. Beim Clipping fasst er jeweils zwei Dreiecke des
entstehenden Fächers zusammen. Der Puffer bleibt bei 48 Vertices, die
Codegröße des Viewers steigt um 6.092 Byte.

Der SH-4-Prüflauf verglich 160 Ansichten der fünf indizierten Räume.
Nach Auflösen der Strips stimmten alle 7.200 Dreiecke einschließlich
Reihenfolge, Orientierung, Texturkoordinaten und Farben überein. Der
Test akzeptiert zyklisch gedrehte Eckpunkte mit identischer Orientierung.
Zusätzlich prüft er 20 Kombinationen aus Clipping, Farbwechsel und
verbleibendem Dreiecksbudget.

| Messwert über 160 Ansichten | Einzelne Dreiecke | Strips |
|---|---:|---:|
| Vertices | 21.600 | 16.346 |
| Vertex-Daten ohne Polygon-Header | 691.200 B | 523.072 B |
| Geometrieberechnung mit Kopie in RAM | 75,636 ms | 69,997 ms |

2.627 Paare sparen 168.128 Byte (24,3 %). Der separate Prüflauf
verwendet für beide Varianten den Vertex-Cache und erfasst die Daten
vor der TA-Übergabe. Die Zeit enthält keine GPU-Messung.

| Flycast, 645 Bilder | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard vorher | 59,81 | 18,477 | 21,128 |
| Standard mit Strips | 59,81 | 18,478 | 21,044 |
| Belastungstest vorher | 59,81 | 18,696 | 23,271 |
| Belastungstest mit Strips | 59,81 | 18,699 | 23,272 |

Auf den beiden Teststrecken blieben die Bildzeiten praktisch gleich.

Der statische Flycast-Bildvergleich mit gemeinsamem 128×128-VQ-Panel,
Mipmaps und aktivierter Framebuffer-Emulation ergab bei zwei identischen
Listen null Unterschiede. Beim Wechsel zu Strips änderten sich 8 von
307.200 Pixeln um höchstens eine RGB565-Stufe je Farbkanal. Mit
Modifier-Schatten wurden danach 4.636 Pixel dunkler. Die Übereinstimmung
der Vertex-Attribute garantiert also keine pixelgleiche Rasterisierung.

### Offline-Reihenfolge für längere Strips und den Vertex-Cache

Der Konverter ordnet mit `--strips` die Dreiecke innerhalb der bestehenden
Achtergruppen um. Er erhält die Orientierung, Farbe und Gruppenzugehörigkeit.
Die fünf DCA2-Dateien bleiben zusammen 13.240 Byte groß. Der Renderer
kann einen Strip bis zur Gruppengrenze auf acht Dreiecke verlängern.

| SH-4-Prüflauf, 160 Ansichten | Bisherige Paare | Neue Reihenfolge |
|---|---:|---:|
| Vertices | 16.346 | 16.132 |
| Vertex-Daten ohne Polygon-Header | 523.072 B | 516.224 B |
| Kameratransformationen mit Cache | 13.886 | 13.513 |
| Geometrieberechnung mit Kopie in RAM | 69,997 ms | 69,425 ms |

Die 7.200 Dreiecke ergaben 2.185 Paare und 156 längere Strips mit
bis zu sieben Dreiecken sowie einzelne Dreiecke. Gegenüber dem bisherigen
Paarverfahren sank die Datenmenge um 1,3 %. Gegenüber der Einzelübertragung
mit 691.200 Byte beträgt die Ersparnis 25,3 %. Die Nummerierung nach erster
Verwendung allein ergab nach der Umordnung 13.924 Transformationen. Die
Verteilung auf 64 Cache-Plätze senkte diesen Wert auf 13.513, rund 2,7 %
unter dem Stand vor der Umordnung. Die Zeiten sind Einzelmessungen.

| Flycast, 645 Bilder | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard mit Paaren | 59,81 | 18,478 | 21,044 |
| Standard mit neuer Reihenfolge | 59,81 | 18,474 | 20,998 |
| Belastungstest mit Paaren | 59,81 | 18,699 | 23,272 |
| Belastungstest mit neuer Reihenfolge | 59,81 | 18,700 | 23,277 |

Die Bildrate blieb gleich. Der Dreiecksvergleich prüfte die neue
Reihenfolge mit und ohne Strips. Beim statischen RGB565-Vergleich
unterschieden sich acht von 307.200 Pixeln um höchstens eine Stufe
pro Farbkanal. Der Modifier-Schatten verdunkelte 4.636 Pixel.

## Vorberechnetes Licht und Raumsichtbarkeit

Im Treppentest mit fünf Räumen belegen die Lichtwerte für 580 Vertices
zusätzlich 1.160 Byte. Die Geometrie inklusive Begrenzungsboxen belegt
damit 17.232 Byte. Die Sichtbarkeitstabelle benötigt weitere 32 Byte.
Der Renderer spart pro beleuchtetem Vertex die Distanzberechnung und
Division für das statische Licht. Das Kameralicht bleibt dynamisch.

| Flycast mit DCA3 und DCP3, je 645 Bilder | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard | 59,79 | 18,461 | 22,836 |
| Belastungstest | 59,79 | 18,695 | 23,294 |

Gegenüber 59,81 FPS im vorherigen Test ist kein Bildratengewinn
nachweisbar. Die kurze Verzweigung bietet kaum zusätzliche Gelegenheiten
zum Aussortieren von Räumen. Im Test mit 160 Blickwinkeln waren alle
691.200 Ausgabebytes mit und ohne Vertex-Cache identisch. Der Strip-Pfad
benötigte 516.224 Byte. Die Messwerte stammen aus dem Emulator.

## Optionale Textur-LOD für Portalräume

Die Testszene verwendet 256er-VQ-Texturen und 128er-Fernvarianten mit
Mipmaps. Im Belastungstest hat Raum 4 eine 512er-Nahtextur ohne Mipmaps.
Die Werte betreffen den Cache für die Raumtexturen ohne das gemeinsame
Panel. Jeder Flycast-Lauf umfasst 645 Bilder.

| Variante | FPS | P95 (ms) | Maximum (ms) | Ladevorgänge | VRAM-Spitze (Byte) |
|---|---:|---:|---:|---:|---:|
| Standard | 59,79 | 18,461 | 22,836 | 7 | 95.616 |
| Standard mit LOD | 59,79 | 18,887 | 22,997 | 15 | 95.616 |
| Belastungstest | 59,79 | 18,695 | 23,294 | 11 | 95.616 |
| Belastungstest mit LOD | 59,79 | 19,261 | 25,828 | 17 | 91.488 |

Eine Ferntextur benötigt inklusive VQ-Codebuch 7.520 Byte gegenüber
23.904 Byte für eine 256er-Textur. Am Start passen drei Nah- und zwei
Ferntexturen gleichzeitig in 86.752 Byte. Der Wechsel zwischen den
Stufen erhöht die Zahl der Ladevorgänge auf dieser kurzen Strecke.
Die P95-Zeiten stiegen in beiden Läufen. Die Funktion bleibt optional.

## Geometrisches LOD für rechteckige Flächen

Die fünf Testräume enthalten zusammen 964 Dreiecke in der Nahansicht
und 474 in der Fernansicht. Die zusätzlichen Indexlisten und
Begrenzungsboxen erhöhen den Speicherbedarf von 17.232 auf 23.436 Byte.
Positionen und vorberechnete Lichtwerte werden gemeinsam genutzt.

| SH-4-Test in Flycast, 80 Fernansichten | Voll | Reduziert |
|---|---:|---:|
| Eingereichte Dreiecke | 15.424 | 7.584 |
| Vertex-Transformationen | 9.312 | 4.880 |
| Zeichenroutine inklusive RAM-Kopie, gesamt (µs) | 61.734 | 31.777 |

Der Test zeichnet dieselben Ansichten abwechselnd in beiden Stufen.
Er misst die Zeichenroutine ohne Portalbegrenzung, TA und Bildausgabe.
Die Werte lassen sich daher nicht auf einen kompletten Frame übertragen.

| Strecke mit Textur- und Geometrie-LOD, je 645 Bilder | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard | 59,81 | 18,904 | 22,964 |
| Belastungstest | 59,81 | 19,204 | 25,824 |

Beide Fahrten aktivierten die Ferngeometrie der Räume 3 und 4. Gegenüber
59,79 FPS bei reinem Textur-LOD blieb die Bildrate praktisch gleich.

## Animationsraten und schräge Deckenleuchten

Der SH-4-Schattentest misst für das animierte Kalibrierungsziel je eine
simulierte Sekunde bei drei festen Kamerapositionen. Die Dreieckszahl
beschreibt die letzte Pose vor dem Clipping.

| Kamera-X | Posen pro Sekunde | Dreiecke |
|---:|---:|---:|
| 0 | 30 | 60 |
| −28 | 15 | 38 |
| −56 | 10 | 38 |

Der Schuss in Tick 181 traf die Brust. Im Bildpuffertest verdunkelte der
Modifier 4.636 Pixel. Der Test verwendet die bisherige Treppenszene.

Für die folgenden Messungen erweitert `--facets` die fünf Räume um zehn
schräge sechseckige Leuchten. Die Leuchten allein benötigen in der Ferne
40 statt 60 Dreiecke. Die gesamte Raumgeometrie mit beiden LOD-Verfahren
umfasst 1.024 Dreiecke in der Nähe und 514 in der Ferne.

| 80 isolierte Fernansichten in Flycast | Voll | Reduziert |
|---|---:|---:|
| Eingereichte Dreiecke | 16.384 | 8.224 |
| Vertex-Transformationen | 10.496 | 5.936 |
| Zeichenroutine inklusive RAM-Kopie, gesamt (µs) | 65.544 | 34.668 |

| Strecke mit Leuchten, je 645 Bilder | FPS | P95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| Standard | 59,81 | 18,913 | 22,975 |
| Belastungstest | 59,81 | 19,222 | 25,837 |

Die Fernansichten messen die Raumgeometrie ohne das animierte Ziel.
Die vollständigen Strecken enthalten das Ziel und beide LOD-Verfahren.
Die Messungen isolieren keinen FPS-Gewinn durch die Animationsrate.

## Neun animierte Figuren in Flycast

`make -C dc crowdprobe` baut den separaten Test. Aufbau und Start stehen
in `dc/viewer/README.md`. Die neun Figuren belegen mit ihren unabhängigen
Posen, Trefferboxen und Zeichenpuffern insgesamt 29.016 Byte. Die Kamera
bleibt fest. Jede Variante umfasst 60 Aufwärmbilder und 240 Messbilder.
Für zwei nahe, drei mittlere und vier entfernte Figuren gelten dieselben
Regeln zur Entfernung rückseitiger Dreiecke.

| Verfahren | Posen gesamt | Max. Posen pro Bild | Animation Ø (µs) | P95 (µs) | Maximum (µs) |
|---|---:|---:|---:|---:|---:|
| Fest 30 Hz | 1.080 | 9 | 438,3 | 856 | 3.356 |
| 30/15/10 Hz synchron | 580 | 9 | 236,8 | 851 | 859 |
| 30/15/10 Hz zeitversetzt | 580 | 3 | 237,8 | 302 | 306 |

Die Animationszeit umfasst die Auswahl der fälligen Figuren, die
Posenberechnung und den Neuaufbau ihrer Dreiecke. Die zeitversetzte
Variante verteilt dieselben 580 Aktualisierungen wie die synchrone.
Dadurch sinkt das 95. Perzentil der Animationszeit um 64,5 Prozent.
Das Maximum des festen Laufs ist ein einzelner Spitzenwert.

Alle drei Varianten erreichten 59,80 FPS. Die P95-Zeit des gesamten
Bildes inklusive PVR-Wartezeit lag zwischen 16,684 und 16,685 ms.
Der Test enthält weder KI noch Schatten, Kämpfe oder Raumwechsel.
Er misst die Arbeit an den zweiknochigen Testfiguren im Emulator.

## Belastungstest mit 16, 32 und 64 Figuren

Die größere Halle hält drei nahe und fünf mittlere Figuren an festen
Positionen. Die übrigen 8, 24 oder 56 Figuren stehen in den hinteren
Reihen. Jede Variante umfasst 60 Aufwärmbilder und 240 Messbilder.
Das Programm prüft für jede Figur, ob alle nach der Rückseitenprüfung
verbliebenen Dreiecke eingereicht wurden. Figuren können sich gegenseitig
verdecken. Die Messung schließt KI, Schatten und Raumwechsel aus.

| Figuren | Verfahren | Posen pro Bild max. | Animation Ø (ms) | P95 (ms) | Maximum (ms) |
|---:|---|---:|---:|---:|---:|
| 16 | Fest 30 Hz | 16 | 0,753 | 1,502 | 1,506 |
| 16 | Adaptiv | 16 | 0,394 | 1,502 | 1,506 |
| 16 | Adaptiv zeitversetzt | 5 | 0,407 | 0,482 | 2,885 |
| 32 | Fest 30 Hz | 32 | 1,491 | 2,974 | 2,975 |
| 32 | Adaptiv | 32 | 0,644 | 2,971 | 2,975 |
| 32 | Adaptiv zeitversetzt | 7 | 0,647 | 0,671 | 0,673 |
| 64 | Fest 30 Hz | 64 | 2,973 | 5,925 | 5,925 |
| 64 | Adaptiv | 64 | 1,146 | 5,923 | 5,925 |
| 64 | Adaptiv zeitversetzt | 13 | 1,149 | 1,242 | 1,246 |

Bei 64 Figuren sank die Anzahl der Posenberechnungen von 7.680 auf
2.900 pro Messlauf. Der Zeitversatz senkte das 95. Perzentil der
Animationszeit gegenüber der synchronen adaptiven Variante um 79 Prozent.
Bei 16 Figuren fiel ein einzelner hoher Messwert von 2,885 ms auf.

Alle neun Läufe erreichten in Flycast 59,80 FPS. Das 95. Perzentil für
das gesamte Bild lag bei 16,684 bis 16,685 ms. Einschließlich der Halle
wurden maximal 953, 1.481 und 2.545 Dreiecke pro Bild eingereicht.
Das Limit von 3.600 wurde nie erreicht. Der Test reserviert in allen
Stufen 206.336 Byte für 64 Figuren. Die Leistungsgrenze liegt für diese
Szene außerhalb der getesteten Stufen. Die Werte erlauben keine Aussage
über die maximale Zahl aktiver Gegner auf einer echten Dreamcast.

## Schatten und Taschenlampe in den echten Karten

Gemessen in Flycast mit `make -C dc flycast OPT="-Os -DDC_FRAMESTATS"`,
Mittel über je 60 Bilder. „Zeichnen“ ist die CPU-Zeit für das ganze Bild
der Welt. Die Werte gelten für den Emulator, nicht für echte Hardware.

| Stelle | Zeichnen ohne | Zeichnen mit | Anteil |
|---|---:|---:|---|
| `demo_mc_underground`, zwei Zombies, Schatten | 15,5 ms | 16,3 ms | 792 Dreiecke, 0,8 ms |
| `demo_mars_city1`, Kontrollraum im Intro, Schatten | | | bis 915 Dreiecke, bis 1,6 ms |
| TDM `training_mission`, sitzende Gäste, Schatten | 48,2 ms | 49,0 ms | 816 Dreiecke, 0,8 ms |
| `demo_mars_city2`, Taschenlampe in großer Halle | 13,8 ms | 18,7 ms | rund 360 Dreiecke, 4,9 ms |

Die Tabelle wurde ohne HUD gemessen. Wie im Spiel, also mit HUD, ergeben
sich diese Bildraten (Stand vor den Änderungen an der Spiellogik, siehe
unten):

| Stelle, mit HUD | Ohne Schatten und Lampe | Mit Schatten und Lampe |
|---|---:|---:|
| `demo_mars_city2`, große Halle | 30–38 FPS | 26–27 FPS |
| `demo_mc_underground`, zwei Zombies | 25–28 FPS | 22 FPS |

### Schatten von Gegenständen

Türen, Kisten, Regale und Möbel werfen ebenfalls Schatten. Das Spiel misst
jedes Modell beim ersten Anblick, höchstens eines pro Bild, und merkt sich
bis zu vier Quader dafür. Teile, die weniger als die Hälfte ihrer Fläche
füllen (Türrahmen, Geländer), werfen keinen Schatten, sonst entstünde aus
der Öffnung eine dunkle Wand. Ganze Aufzugkabinen und Dinge mit weniger als
9 Einheiten Radius bleiben ebenfalls außen vor.

Verglichen mit dem Stand, in dem nur Figuren Schatten warfen, ohne
Taschenlampe:

| Stelle | Zeichnen vorher | Zeichnen jetzt |
|---|---:|---:|
| `demo_mc_underground`, Regal und zwei Zombies | 14,1 ms | 14,6 ms |
| `demo_mc_underground`, Gang mit Tür | 25,6 ms | 26,0 ms |
| `demo_mars_city2`, Labor mit Geräten | 23,0 ms | 23,8 ms |
| TDM `training_mission`, Start | 22,1 ms | 22,4 ms |
| TDM `training_mission`, sitzende Gäste | 42,5 ms | 42,8 ms |

Jedes Ding wirft nur den Schatten seines stärksten Lichts. Liegt es im
Dunkeln oder ist dieses Licht verdeckt, wirft es keinen. Das gilt in der
Demo für viele Türen; ihr Schatten fällt deshalb selten auf.

### Relief im Licht der Taschenlampe

Der PVR kann Normal-Maps selbst beleuchten. Jedes beleuchtete Dreieck in
der Nähe geht dafür zweimal an ihn: erst die Normal-Map, deren Helligkeit
im Alpha-Kanal des Bildes landet, dann das Licht, multipliziert damit.
Gleichzeitig wurde das Licht selbst billiger: Abgewandte Dreiecke werden
nicht mehr beleuchtet und zerteilt, und Kartenteile neben dem Lichtkegel
fallen vorher weg. Beides hebt sich ungefähr auf:

| Stelle, CPU-Zeit für das Licht | Vorher, ohne Relief | Jetzt, mit Relief |
|---|---:|---:|
| `demo_mc_underground`, Regal und zwei Zombies | 2,7 ms | 2,8 ms |
| `demo_mc_underground`, Gang mit Tür | 8,8 ms | 9,3 ms |
| `demo_mars_city2`, große Halle | 8,7 ms | 7,8 ms |

Die Normal-Maps sind höchstens 128 × 128 Texel groß und ungefiltert, denn
filtern kann der PVR sie nicht. Sie kosten auf der Disc 4 MB (Demo) oder
8 MB (`training_mission`) und je bis zu 7 KB Videospeicher, aber nur,
solange das Licht auf sie fällt. Die Messung stammt aus Flycast; die Zeit,
die der Grafikchip einer echten Konsole für den zweiten Durchgang braucht,
ist darin nicht enthalten.

### Relief auf Figuren

Figuren bis 200 Einheiten Entfernung zeigen das Relief im Licht ihrer stärksten
Lampe (`LightFigure`, `NoteFigure` und `DrawFigures`). Der erste Durchgang lässt
dieses Licht weg und merkt sich die fertigen Ecken, der zweite schickt sie mit
Normal-Map und Licht. Mehr als 1536 Ecken pro Bild gibt es nicht, danach folgt
die Beleuchtung wie bisher ohne Relief.

| Stelle (Flycast), CPU-Zeit fürs Zeichnen | ohne | mit Relief |
|---|---:|---:|
| `demo_mc_underground`, zwei Zombies vor dem Regal | 10,1 ms | 12,9 ms |
| `demo_mars_city2`, große Halle, niemand nah | 22,7 ms | 22,7 ms |
| TDM `training_mission`, eine beleuchtete Wache | 22,6 ms | 25,3 ms |

Der Konverter speichert dafür je Ecke die Richtung der Textur. An den Nähten
gespiegelter Texturen verdoppelt er Ecken; `models.dcw` wächst um 6 % (Demo) oder
10 % (`training_mission`). Hände und Waffen des Spielers bleiben ohne Relief:
So nah sieht man die ungefilterten Texel. Wo sich die Richtung des Lichts
innerhalb eines Dreiecks zu weit dreht, läuft das Relief aus, denn der PVR kann
sie nur in Grenzen verlaufen lassen. `r_dcFigureBump 0` schaltet alles ab. Die
Zeit des Grafikchips einer echten Konsole ist nicht enthalten.

## HUD

Das HUD wird höchstens alle 100 ms neu berechnet (`HudHook` in
`dc/sys/dc_world.cpp`). In den Bildern dazwischen gehen die gemerkten
Rechtecke direkt an den PVR. Der Speicher dafür ist 20 KB groß. Passt ein
HUD nicht hinein, wird es wie früher in jedem Bild berechnet.

| HUD | Kosten pro Berechnung | Mittel pro Bild jetzt |
|---|---:|---:|
| Doom 3, normal | rund 5 ms | 1,9 ms |
| Doom 3, mit neuem Auftrag eingeblendet | 8,6 ms | 3,2 ms |

Vorher fielen die Kosten einer Berechnung in jedem Bild an. Die Halle lief
damit mit 21–25 statt 26–27 FPS, der Raum mit den Zombies mit 19–21 statt
22 FPS (jeweils mit Schatten und Taschenlampe).

## Spiellogik

Das Spiel rechnet in festen Schritten von 1/60 Sekunde. Dauert ein Bild
länger, folgen mehrere Schritte pro Bild, und jede Millisekunde pro Schritt
zählt doppelt oder mehrfach. Folgendes macht die Schritte billiger:

- Posen, Fußplatzierung und Blickrichtung der Gegner entstehen nur im
  letzten Schritt vor dem Bild (`dc_stepsLeft`). Die Glättung gleicht die
  ausgelassenen Schritte aus. Bewegung, KI-Skripte, Treffer und
  Animationsereignisse von Doom 3 laufen weiter in jedem Schritt.
- In The Dark Mod dürfen Figuren in Schritten ohne Bild aussetzen, höchstens
  drei hintereinander. Der nächste Schritt holt die Zeit nach. Das Spiel
  kennt dieses Verfahren schon für entfernte Figuren.
- Flammen, die sich nur leicht bewegen, berechnen ihr Lichtvolumen nicht mehr
  neu. Der Zeichner braucht davon nur den Ort des Lichts.
- Die lange Kollisionsabfrage nach unten, die vor dem Sturz aus der Karte
  schützt, läuft nur noch, wenn der Spieler keinen Boden berührt.
- Wurzeln rechnet der SH4 mit `fsqrt`. Posen und Kollisionen werden mit `-O2`
  statt `-Os` übersetzt, das kostet 12 KB.

Zeit für ein ganzes Bild, mit HUD und Schatten:

| Stelle | Vorher | Jetzt | Bildrate jetzt |
|---|---:|---:|---:|
| `demo_mc_underground`, zwei Zombies | 37,6 ms | 30,0 ms | 33 FPS |
| dasselbe mit Taschenlampe | 44,8 ms | 32,8 ms | 30 FPS |
| `demo_mars_city2`, große Halle, Taschenlampe | 36–38 ms | 34–36 ms | 28–29 FPS |
| TDM `training_mission`, Start | 88 ms | 42 ms | 24 FPS |
| TDM `training_mission`, sitzende Gäste | 235 ms | 94 ms | 11 FPS |

Zur Kontrolle liefen zwei Wachen von The Dark Mod im alten und im neuen
Stand 48 Sekunden lang nebeneinander. Ihre Wege wichen um höchstens 6
Einheiten ab. Auch Alarmstufe und Angriffe traten in beiden Ständen auf.

### Volle Räume

Eine Messung je Funktion zeigte, wohin die Zeit in vollen Räumen geht. In The
Dark Mod war das teuerste nicht eine der Figuren, sondern der Spieler selbst:
Zweimal pro Schritt prüfte er seinen Stand gegen jeden Körper in der Nähe.
Geändert wurde:

- Der Spieler prüft nur noch feste Dinge, und das nicht erneut, solange er
  sich nicht bewegt hat (`idPhysics_Player::CheckGround`). Die Suche nach
  Wasser fragt nur noch nach Wasser.
- Beine und Kopf des eigenen Körpers werden nicht mehr nachgeführt. Man sieht
  sie nur in der Ansicht von außen, dort geschieht es weiter.
- Figuren, die auf der Stelle stehen und nur schwanken, prüfen den Boden vor
  dem Bild und sonst höchstens alle 50 ms. Der Weg dazwischen wird
  nachgeholt.
- Orte, Lichter, Grenzen und Monitore gehen erst im letzten Schritt vor dem
  Bild an den Zeichner. Alle Figuren außer der Waffe haben auch nur noch dort
  eine neue Pose.
- Die Sichtbarkeit der Räume wird wiederverwendet, bis der Spieler den Raum
  wechselt oder eine Tür auf- oder zugeht.
- In The Dark Mod rechnet das Skript der bewegten Fackeln nur noch vor einem
  Bild und nur in sichtbaren Räumen. Der Ort hängt allein von der Zeit ab.
- Körper, die eben nichts berührt haben, suchen erst nach 60 ms wieder nach
  Dingen zum Anstoßen. Bei einem Angriff gilt das nicht.

| Stelle (Flycast) | Bild vorher | Bild jetzt | davon Logik |
|---|---:|---:|---:|
| TDM `training_mission`, sitzende Gäste | 57 ms | 40 ms | 29 → 13 ms |
| Intro, Fenster zum Mars | 39–44 ms | 36–40 ms | 11–13 → 7–8 ms |

Der Raum mit den zwei Zombies in `demo_mc_underground` lief schon mit der
vollen Bildrate.

Zur Kontrolle liefen alter und neuer Stand nebeneinander: Laufen, Springen,
Ducken und Schieben an Wänden, zwei angreifende Zombies, das Intro und eine
Wache von The Dark Mod. Bilder und Verhalten stimmten überein.

### Zeichnen im Gästeraum

Danach fielen im selben Raum 27 der 40 ms auf das Zeichnen. Gemessen je Figur
und je Kartenstück zeigte sich, dass vor allem der Konverter Arbeit
verschenkte:

- **Eckpunkte zusammenlegen:** Bei manchen Köpfen hatte jedes Dreieck seine
  eigenen Eckpunkte. Das rechnet mehr und ließ nichts zum Vergröbern übrig.
  Gleiche werden jetzt eins, in der Karte auch solche, die sich nur in der
  Normalen unterschieden und fast das gleiche Licht haben (`weld`).
- **Stücke wachsen lassen:** Karte und Modelle wurden in der Mitte geteilt, bis
  ein Stück klein genug war. Ein Leuchter hatte so 85 Eckpunkte für 41
  Dreiecke. Jetzt wächst ein Stück entlang seiner Kanten (`pieces.py`).
- **Zweite grobe Fassung** für Figuren ab knapp 300 Einheiten, höchstens eine
  Einheit daneben. Zähne und Zunge fehlen schon in der ersten.
- **Grobe Fassung für Dekoration**, die in The Dark Mod zur Karte gehört. Sie
  benutzt die ersten Eckpunkte des Stücks und braucht nur eigene Streifen.
  Teile, die dabei Fläche verlieren, bleiben wie sie sind: Sonst
  verschwinden die Stäbe von Fenstergittern.
- **Streifen am Betrachter:** Reicht ein Stück hinter den Betrachter, wurde es
  in einzelnen Dreiecken gezeichnet. Jetzt gilt das nur noch für die
  Dreiecke, die wirklich geschnitten werden.
- **Lampen:** Ein Befehl des SH4 (`ftrv`) rechnet vier Lampen auf einmal.

| `training_mission`, sitzende Gäste (Flycast) | vorher | jetzt |
|---|---:|---:|
| Bild | 40 ms | 30 ms |
| Zeichnen | 27,1 ms | 18,2 ms |
| davon Karte | 9,5 ms | 7,7 ms |
| davon Figuren | 10,6 ms | 4,4 ms |
| Speicher für Dreiecke | 415 KB | 290 KB |

Weitere Stellen, Zeit für das Zeichnen: Lager der Trainingsmission 24,5 →
17,4 und 19,1 → 15,1 ms, Zombies in `demo_mc_underground` 10,9 → 10,0 ms, Anfang
von `demo_mars_city2` 15,6 → 14,8 ms. Die Karte der Trainingsmission schrumpft
von 9,2 auf 7,3 MB. Eine Disc von früher läuft weiter, schneller wird es erst
mit einer neu erstellten.

Dabei fiel ein alter Fehler auf: Ein Stück kann nur 64 Wiederholungen seiner
Textur fassen. Lagen Flächen eines Materials weiter auseinander, wurde
abgeschnitten und die Textur verschmierte, bei rund 2.300 Stücken der vier
Testkarten. Jeder Teil rückt jetzt um ganze Wiederholungen zur Null
(`settle`). Übrig sind 42, fast alle von einfarbig schwarzen Flächen.

## Flackernde und schaltbare Lampen

Das Licht der Karte steht als Farbe an den Eckpunkten. Lampen, die flackern,
geschaltet oder zerstört werden können, haben dort eine eigene Ebene mit
ihrer Stärke. Die Engine wertet das Material der Lampe aus, bei manchen auch
die Lautstärke ihres Tons, und addiert das Ergebnis beim Zeichnen
(`AddLamps` in `dc/sys/dc_world.cpp`, Format in `tools/d3dc/d3dc/world.py`).

Zwei Ebenen pro Kartenstück passen in Bytes, die vorher leer waren. Nur wo
sich mehr Lampen überlappen, kommt Speicher dazu:

| Karte | Eigene Lampen | Zusätzlich für die ganze Karte |
|---|---:|---:|
| `demo_mars_city1` | 48 von 429 | 6 KB |
| `demo_mars_city2` | 156 von 584 | 14 KB |
| `demo_mc_underground` | 279 von 595 | 153 KB |
| TDM `training_mission` | 72 von 313 | 8 KB |

| Stelle | Eckpunkte mit Lampen | Zeit pro Bild |
|---|---:|---:|
| `demo_mc_underground`, zwei Zombies | 924 | 0,1–0,4 ms |
| `demo_mc_underground`, Gang | 3.873 | 1,3 ms |
| `demo_mars_city2`, große Halle | 4.400–6.500 | 0,9–1,7 ms |
| TDM `training_mission`, Start | 3.641 | 0,9 ms |
| TDM `training_mission`, sitzende Gäste | 6.384 | 1,5 ms |

Pro Kartenstück sind es höchstens sechs Lampen, weitere bleiben wie bisher im
festen Licht. Lampen, die nur um 10 % schwanken, gelten als fest.

## Licht von Geschossen und Explosionen

Geschosse, Explosionen und das Mündungsfeuer der Gegner beleuchten Wände,
Boden und Gegenstände im selben Durchgang wie die Taschenlampe
(`FindBeams` in `dc/sys/dc_world.cpp`), höchstens vier Lichter gleichzeitig.
Die Lichter des Spielers haben Vorrang. Ein Feuerball kostet 2 bis 4 ms pro
Bild, eine große Explosion mit Taschenlampe kurzzeitig bis 9 ms. Bei 1.000
Dreiecken ist Schluss, dann bleiben die entferntesten Flächen dunkel.

Die Demo enthält keine Gegner mit Feuerbällen. Getestet wurde mit
`testProjectile projectile_impfireball`, einem Befehl der Messversion
(`-DDC_FRAMESTATS`), der das Geschoss über den normalen Spielcode abfeuert.

## Speicher für die Dreiecke eines Bildes

Der Tile Accelerator legt jedes Dreieck eines Bildes im Videospeicher ab:
60 Byte pro Streifenstück von bis zu 6 Dreiecken und 24 Byte pro Dreieck, auch
wenn es dem Betrachter den Rücken zukehrt. Ist der Puffer voll, fehlt auf der
Konsole der Rest des Bildes. Flycast bildet das nicht nach, deshalb zählt der
Mess-Build mit (`-DDC_FRAMESTATS`, Zeile `[STATS] tile lists`), und
`r_dcSweep 1` blickt von beiden Seiten jedes Portals einer Karte in drei
Richtungen. Mit 640 KB pro Bild sah das so aus:

| Karte | Blicke | größter Bedarf vorher | davon über 640 KB | ohne Begrenzung | mit Begrenzung |
| --- | ---: | ---: | ---: | ---: | ---: |
| demo_mars_city1 | 330 | mindestens 1.218 KB | mindestens 4 | 778 KB | 698 KB |
| demo_mars_city2 | 732 | 1.239 KB | 15 | 497 KB | 497 KB |
| demo_mc_underground | 402 | 1.640 KB | 50 | 833 KB | 675 KB |
| training_mission (TDM) | 546 | nicht gemessen | | | 677 KB |

Vier Änderungen in `dc/sys/dc_world.cpp`:

- Abgewandte Dreiecke und solche neben dem Bild gehen nicht mehr an die
  PowerVR. Die Streifen werden dort geteilt.
- Von einem Raum wird nur gezeichnet, was durch seine Portale zu sehen ist,
  mit 48 Einheiten Zugabe: Manche Öffnung ist größer als ihr Portal. Vorher
  zählte jeder Raum mit dem ganzen Sichtfeld. Räume, die im schwarzen Himmel
  zu schweben schienen, sind damit auch weg.
- Der Puffer hat jetzt 712 KB. Die 72 KB kommen von den Kachel-Listen: Von
  3.600 Reserveblöcken waren höchstens rund 2.000 nötig, jetzt noch rund
  1.100 von 2.400. Texturen verlieren nichts.
- Ab 592 KB fallen in den nächsten Bildern winzige Dreiecke weg, dann kleine
  ferne Teile, bis es passt. Sofort greift eine feste Grenze: zuerst für die
  Karte, dann für Figuren, dann für Effekte. HUD und Text behalten immer Platz.

Der Vergleich mit und ohne Weglassen (`r_dcCull 0`, `r_dcSweepStep N`) ergab in
60 Ansichten der Demo keine fehlende Stelle. 8 davon weichen ab: Dort zeigte
das alte Bild Räume im Nichts oder lief ohne Weglassen in die Speichergrenze. Zeichenzeit in Flycast:

| Stelle | vorher | nachher |
| --- | ---: | ---: |
| demo_mc_underground, Gang mit Räumen dahinter | 35,1 ms | 27,6 ms |
| demo_mc_underground, zwei Zombies | 13,9 ms | 14,1 ms |
| demo_mars_city2, Halle | 30,9 ms | 32,3 ms |

Flycast rechnet die Zeit für die Übertragung zur PowerVR kaum mit. Auf der
Konsole sollte das Weglassen mehr bringen, gemessen ist das nicht.

## Volle Szenen: das Intro mit dem Fenster zum Mars

Im Intro von `demo_mars_city1` fliegt das Schiff am Fenster des Kontrollraums
vorbei: drei Personen, zehn Monitore, Partikel und ein Schiff mit 5.424
Dreiecken. Das waren rund 12 Bilder pro Sekunde. Zeit pro Bild in Flycast,
Mittel über je 60 Bilder:

| | vorher | nachher |
| --- | ---: | ---: |
| Monitor am Anfang (Landeanflug) | 28–32 ms | 20–21 ms |
| Fensterszene, gesamt | 78–84 ms | 39–44 ms |
| davon Zeichnen | 58 ms | 28–31 ms |
| davon Monitore | 24–32 ms | 5–8 ms, inzwischen rund 4 ms |
| davon Figuren und Schiff | 12–15 ms | 8–10 ms |
| längstes Bild am Kameraschnitt | 177–255 ms | rund 80 ms, inzwischen 44 ms |

- **Monitore:** Ein GUI in der Welt wird nur noch einige Male pro Sekunde
  ausgewertet, dazwischen kommen seine Bilder aus einer Aufzeichnung
  (`GuiRecord`, 80 KB, belegt beim ersten Monitor). Auf dem Schirm große
  kommen öfter dran, teure seltener, und pro Bild nur das, das am längsten
  wartet. Bewegt sich der Zeiger darauf, wird es sofort ausgewertet.
  Buchstaben unter einem halben Pixel fallen weg. `r_dcGuiRecords 0` schaltet
  das ab.
- **Monitore vorbereiten:** Das Zerlegen eines GUI-Texts dauert rund 1 ms pro
  KB Fenster, 9–49 ms pro Monitor; das Lesen von der Disc sind davon nur 2 ms.
  Bisher geschah es beim ersten Anblick, am Kameraschnitt für acht Monitore
  kurz nacheinander. Jetzt werden vor dem ersten Bild einer Karte und nach dem Laden
  eines Spielstands die nächstgelegenen Monitore eingelesen (`PreloadGuis`,
  Reihenfolge nach Türen und Abstand): im Intro 22 Flächen in 0,7 s, sonst
  0–0,3 s. Zusammen dürfen nur gezeichnete GUIs 1 MB belegen; darüber oder
  unter 2 MB freiem Speicher werden die am längsten nicht gezeichneten
  freigegeben. Spielstände werden dadurch nicht größer. Längstes Bild am
  Schnitt 58 → 32 und 84 → 44 ms. Kurz danach wird es einmal wiederholt: Viele
  Gegenstände von The Dark Mod erscheinen erst, wenn der Spieler die Mission
  startet.
- **Platz der Aufzeichnungen:** Eine neue Aufzeichnung überschrieb im Ring oft
  einen Monitor, der noch zu sehen war. Der musste sofort neu ausgewertet
  werden, so kamen im Fensterraum immer zwei große (je 10 ms) in dasselbe
  Bild. Jetzt sucht jede eine Lücke zwischen den sichtbaren (`PlaceFor`).
- **Buchstaben:** Folgt im selben Text ein Zeichen mit gleichem Material und
  gleicher Farbe, übernimmt es alles vom vorigen (`Repeated`), und ein
  Buchstabe ganz im Ausschnitt wird nicht zugeschnitten. Zusammen mit dem
  Platz: Monitore am Schnitt 6,3 → 4,0 ms im Mittel, längstes Bild der
  Fensterszene 58 → 44 ms.
- **Figuren:** Gelenke und Licht laufen über die Vektorbefehle des SH4
  (`fipr`, `ftrv`). Zwei Zombies am Regal: 7,9 → 6,9 ms, ohne die nächste
  Zeile.
- **Grobe Fassung:** Der Konverter legt zu animierten Modellen eine zweite
  mit rund einem Drittel bis der Hälfte der Dreiecke an (`skinlod.py`), 49
  von 83 Modellen der Demo haben eine. Gezeichnet wird sie, sobald sie um
  höchstens 1,3 Pixel abweicht, bei Schiffen 2,6 (`r_dcCoarse`, 0: nie).
  Waffen in der Hand haben keine. `models.dcw` der Demo wächst von 2,7 auf
  3,6 MB. Eine Disc ohne sie läuft weiter.
- **Materialien der Modelle** wurden beim ersten Anblick von der Disc
  gelesen, beim Schiff rund ein Dutzend in einem Bild. Das geschieht jetzt
  beim Laden der Karte und dauert dort rund 0,3 s.
- **Bewegte und flackernde Lampen** bauen kein Polyeder mehr auf, um ihre
  Räume zu finden: Eine Punktlampe ist ein Kasten (rund 1 ms).

In The Dark Mod wurde das aufgeschlagene Buch am Anfang der Trainingsmission in
jedem Bild neu gesetzt: 10,5 → 1,8 ms, das ganze Bild 38 → 24 ms.

Der Rest der Fensterszene sind rund 13 ms Spiellogik für die Figuren und
ihre Animationen und 6 ms für kleine Gegenstände.

## Einschusslöcher, Blut und Brandflecken

Die Engine schneidet solche Flecken aus den Dreiecken der Karte aus. Die liegen
hier im Videospeicher, deshalb macht das `dc_world.cpp` selbst (`MakeDecal`):
aus den Blöcken der Räume, den Türen und den Modellen, die der Fleck berührt.
Platz ist für 64 Flecken mit zusammen 1536 Ecken (36 KB), danach verschwindet
der älteste. Ein Fleck an derselben Stelle ersetzt den vorigen.

Gemessen in Flycast am Regal in `demo_mc_underground`:

- Ein Einschuss kostet einmalig 0,2–0,8 ms, ein Blutspritzer 2–5 ms. Pro Bild
  entsteht mindestens einer und höchstens so viele, wie in 1,5 ms passen, eine
  Schrotladung verteilt sich also auf mehrere Bilder.
- Nach einer Salve mit dem Maschinengewehr dauert das Zeichnen 12,8 ms, mit
  `g_decals 0` sind es 12,7 ms, während des Feuerns rund 4 ms mehr.
- Brandflecken haben erst mit einer neu erzeugten Disc ihren schwarzen Rand,
  vorher zeigen sie nur das Glühen.

## Fallende Körper und Patronenhülsen

Starb ein Zombie, lief das Spiel mehrere Sekunden lang mit rund 8 Bildern pro
Sekunde. Ein Schritt der Gelenkphysik dauerte 20 ms, ein Spielschritt ist aber
nur 16 ms lang: Das Spiel fiel zurück, holte immer mehr Schritte pro Bild nach
und kam nicht mehr heraus. Bei Dauerfeuer kamen 14 Patronenhülsen mit
zusammen 6 ms pro Schritt dazu.

- Ein fallender Körper rechnet höchstens jeden zweiten Schritt, mit doppelter
  Schrittweite, und pro Schritt nur einer (`DC_LateStep` in `Physics_AF.cpp`).
  Hinkt das Spiel hinterher, einer pro Bild. Kein Schritt ist länger als 48 ms:
  Viele Körper zugleich fallen dann langsamer, statt das Spiel aufzuhalten.
  Gebundene Körper behalten ihren Takt. Hülsen rechnen ebenso seltener
  (`dcRates::lateStep`).
- Höchstens zwei statt drei Berührungspunkte je Körperteil und Fläche, und
  Gliedmaßen stoßen nicht mehr aneinander (`af_skipSelfCollision 1`). Sie
  können sich beim Liegen also leicht durchdringen.
- In Doom bleiben höchstens acht Hülsen, die älteste macht Platz.
- Gelenkphysik, Drehungen, Kontakte und der Gleichungslöser werden mit `-O2`
  übersetzt.

Flycast, schlechtester Abschnitt von 60 Bildern, Zeit pro Bild:

| Szene | vorher | jetzt |
|---|---|---|
| Zombie am Regal, Pistole | 123 ms | 35 ms |
| Zombie am Regal, Maschinengewehr | 114–121 ms | 35 ms |
| Zombie am Regal, Schrotflinte | nicht gemessen | 41 ms |
| The Dark Mod, zwei Wachen zugleich | rund 150 ms (nur Halbierung der Schritte) | 62 ms |

In The Dark Mod braucht der Gleichungslöser (`Lcp.cpp`) bei liegenden Körpern
noch bis zu 17 ms pro Schritt, das ist der nächste Ansatz.

## Bewegte Materialien

Bedingungen, Farben und Texturmatrizen werden einmal pro Bild, Material und
Gegenstand ausgewertet, und nur für Materialien, die der Konverter markiert hat
(796 von 1845 in der Demo). An sechs Orten in `demo_mc_underground` und zwei in
`demo_mars_city1` ist das Zeichnen bis auf Messrauschen gleich schnell wie
vorher, zum Beispiel 14,9 und 15,1 ms.

## Himmel, Wunden und Lichtflecken

- Der Himmel besteht aus höchstens sechs Würfelseiten, nur die im Blick werden
  geladen und gezeichnet. Im Kontrollraum der Landung (`demo_mars_city1`) dauert
  ein Bild wie vorher 31–36 ms, das Zeichnen 23–28 ms.
- Wunden rechnen ihre Dreiecke noch einmal mit den Gelenken. Nur die getroffene
  Seite des Körpers bekommt sie, Eckpunkte werden nur einmal umgerechnet: Acht
  Wunden der Schrotflinte aus der Nähe kosten 2–4 ms statt 7 ms im ersten
  Entwurf, eine der Pistole rund 1 ms.
- Ein Lichtfleck sind 14 Dreiecke, von hinten keines.

## Nebel, bewegte Lampen, Anzeigen auf Waffen

- Ohne Nebel im Blick ist kein Unterschied messbar (Zeichnen 9,8 ms). Im Nebel rechnet jeder Eckpunkt seine
  Dichte, die Farbe kommt als zweite Farbe mit demselben Dreieck auf den PVR,
  also ohne zusätzlichen Durchgang. Über der Grube in `demo_mc_underground`
  dauert das Zeichnen im Mittel 10,9 statt 10,6 ms, das Bild unverändert
  17,3 ms. Der Hafen in „No Honour Among Thieves“ (The Dark Mod, 26.000
  Dreiecke, fast alles im Nebel) braucht mit Nebel 3–4 ms mehr.
- Der Konverter teilt Flächen dort, wo der Nebel beginnt. Die Karten wachsen
  dadurch um weniger als 1 %.
- Eine Lampe aus nächster Nähe an Wand, Regal und Figuren kostet rund 3,7 ms
  (275 Dreiecke).

## Berserk und Doppelsicht

Die Sicht wird in eine Textur von 640 × 480 gezeichnet (512 × 480 oder
512 × 256, wenn der Videospeicher knapp ist) und von dort auf den Schirm.
Doppelsicht braucht eine, Berserk zwei davon (je 600, 480 oder 256 KB), weil er
das vorige Bild untermischt. Eine Sekunde nach dem Effekt sind sie wieder frei,
bei Speichermangel sofort. Die Messung ist noch mit 512 × 480:

| Szene (Flycast) | ohne | mit Effekt |
|---|---|---|
| Regal mit zwei Zombies, Berserk oder Doppelsicht | 17,3 ms | 18,7–18,8 ms |
| Halle in `demo_mars_city2`, Berserk | 25–28 ms | 31–34 ms |

Die Konsole zeichnet dabei zwei Szenen je Bild nacheinander. Wie lange ihr
Grafikchip dafür braucht, zeigt Flycast nicht. Die Texturen haben 16 Bit: Flycast
schneidet Farben ab, die Konsole rastert. Der Ausgleich liegt in der Mitte, in
Flycast bleibt das Bild daher etwas dunkler.

## Hitzeflimmern

Heiße Luft und Druckwellen verbiegen auf dem PC das fertige Bild mit einer
Normal-Map. Hier geht das Bild wie bei Berserk erst in eine Textur (640 x 480,
600 KB), und die betroffenen Stellen werden daraus versetzt noch einmal
gezeichnet: heiße Luft als Gitter aus 5 x 5 Feldern mit Wellen, Druckwellen als Ring
aus 160 Dreiecken mit dem Verlauf von `vpring2` mal `vpring1_alpha`. Gemessen in
Flycast, nicht auf einer echten Konsole:

| Stelle | ohne | mit |
| --- | --- | --- |
| Regal mit zwei Zombies, Druckwelle | 18,9 ms | 21–22 ms |
| The Dark Mod, Trainingsmission, Druckwelle | 17,6 ms | 21,7–22,2 ms |

Das kostet nur, solange etwas zu sehen ist. Schwache Verzerrung (Dampf, Fackeln)
bleibt weg: Flycast speichert das Zwischenbild nach jeder Schicht mit 16 Bit,
dunkle Stellen werden dabei stufig und grünlich. Bei einer kurzen Druckwelle
fällt das nicht auf, bei Dampf schon. Weg bleibt auch, was eine Wand verdeckt,
und alles, wenn der Videospeicher für die Textur nicht reicht. Figuren
und Gegenstände vor der heißen Luft werden mit verbogen.

## Wasser

Auf dem PC verbiegt Wasser das Bild dahinter. Der Weg über eine Textur wie bei den
Druckwellen kostete in der Gasse der Trainingsmission rund 4 ms und machte sie in
Flycast stufig und grünlich. Stattdessen bewegen sich die Ecken von Wänden und
Boden unter der Oberfläche selbst, je tiefer, desto mehr, höchstens 3 Einheiten
und nur bis 800 Einheiten Entfernung. Gegenstände und Figuren im Wasser stehen
still, unter Wasser ist der Effekt aus.

| Stelle (Flycast) | ohne | mit |
| --- | --- | --- |
| The Dark Mod, Kanal der Trainingsmission, Zeichnen | 33–34 ms | 35–36 ms |

Ohne Wasser im Bild kostet es nichts.

## Lange Bilder finden

Der Mess-Build (`OPT="-Os -DDC_FRAMESTATS"`) meldet jedes Bild über 55 ms als
`[SLOW]`: Spielschritte, Zeichnen, Lesezeit und die geöffneten Dateien und
Deklarationen. Seine eigenen Ausgaben kosten alle 60 Bilder 60–175 ms, für Filme
und Eindrücke taugt nur der normale Build.

- Beim Lesen aus pk4-Dateien entfällt die Prüfsumme, die niemand auswertet
  (3 % der Zeit in einem Kampf). Bis zum Spiel im Untergrund: 18,7 statt 22,6 s.
- Flycast ohne Grafikkarte lässt Bilder aus: Von rund 30 Bildern pro Sekunde kamen
  in Aufnahmen 11–23 an. `rend.ThreadedRendering=no` zeichnet jedes, läuft dann
  aber langsamer als in Echtzeit.

## Deklarationen im Spielverlauf nachlesen

Die Engine behält von Materialien, Sounds, Partikeln und Objekten nur die Stelle im
Quelltext und liest ihn, wenn sie ihn braucht. Aus dem pk4 hieß das: Datei öffnen
und alles vor der Stelle entpacken, bei `weapons.mtr` bis zu 80 KB für 300 Byte.

Der Creator legt diese Dateien ein zweites Mal ungepackt unter `dctext/` ab (Demo
5,8 MB, The Dark Mod 7,1 MB). Zum Start liest die Engine weiter das gepackte
Archiv, das sind nur etwa 0,7 MB. Eine Kopie mit anderer Länge wird nicht benutzt.

`demo_mc_underground`, Mess-Build in Flycast, gleiche Szene nebeneinander:

| | pk4 | `dctext/` |
|---|---|---|
| Wechsel des Kartenteils (`setviewpos` in einen anderen Teil) | 4.380 ms | 2.982 ms |
| dabei von der Disc | 6.641 KB | 3.343 KB |
| Pistole zum ersten Mal ziehen | 94 ms | 59 ms |
| dabei von der Disc | 428 KB | 279 KB |
| Schrotflinte zum ersten Mal ziehen | 79 ms | unter 55 ms |

In der Trainingsmission von The Dark Mod änderte sich in 30 s nichts Messbares.
Auf echter Hardware dürfte der Gewinn größer sein, weil Flycast die gelesenen
Mengen kaum berechnet (keine Messung).

## Taschenlampe und Figuren im Licht

`idWeapon::AlertMonsters` prüfte in jedem Spielschritt mit zwei Strahlen, ob das Licht
ein Monster weckt. Trifft ein Strahl die Hülle einer Figur, wird sie dafür komplett
verformt (`SkinModelTrace`, 8 % der Zeit). Jetzt ist es ein Strahl in jedem vierten
Schritt, abwechselnd durch die Mitte und daneben.

`demo_mc_underground`, ein Zombie schlägt auf den Spieler ein, Taschenlampe an, Mittel
über je 60 Bilder, Mess-Build in Flycast:

| | vorher | nachher |
|---|---|---|
| Zeit pro Bild | 37–51 ms | 28–33 ms |

Danach kosten auf der Spielseite die Kollisionsabfragen der Bewegung am meisten
(`TranslateTrm…`, zusammen rund 12 %).

## Wechsel des Kartenteils: ein Blick in den Speicher statt vier

Zwischen zwei Teilen sucht `DC_FreeUnusedMedia`, worauf noch jemand zeigt: Modelle,
Definitionen, Materialien und Bilder, jedes Mal ein Lauf über den ganzen Heap. Jetzt
sagen alle vier Suchen zuerst, was sie suchen, ein Lauf merkt sich die Stellen
(bis 64k Einträge, 128 KB, danach wieder frei), und die Suchen lesen nur noch diese.
`-DDC_SCANCHECK` vergleicht beide Wege. Abweichungen gab es nur bei
einzelnen Objekten, und keine war ein echter Zeiger: Freiliste von `malloc`, die
gemerkten Stellen selbst, der Stapel der Suche.

`idStrPool` schob beim Löschen eines Textes alle folgenden nach und ging die ganze
Hashtabelle durch. Jetzt rückt der letzte Text an die Stelle.

`demo_mc_underground`, Teile 19 und 8, Mess-Build in Flycast:

| | vorher | nachher |
|---|---|---|
| Unbenutztes freigeben | 1.000–1.070 ms | 360–400 ms |
| Wechsel im Ganzen | 2.400–2.700 ms | 1.530–1.800 ms |

Meldungen auf der seriellen Schnittstelle: KOS wartet auf jedes Zeichen, auch ohne
Kabel. Bis zur ersten Karte sind es 30 KB, bei 115.200 Baud gerechnet 2,7 s, je Wechsel
3 KB oder 0,3 s. Flycast bildet das Warten nicht ab. Geschrieben wird jetzt nur
noch mit `SERIAL.TXT` auf der Disc, in Mess-Builds und nach einem Absturz.

## Figuren: ein Matrixbefehl für Punkte mit einem Gelenk

54 % der Punkte aller Figuren der Demo hängen an nur einem Gelenk, bei 87 % davon ist
es dasselbe wie beim vorigen. `SkinPositions` lädt dessen Matrix nach XMTRX und
rechnet den Punkt mit einem `ftrv` statt mit drei Zeilen. Die Winkel zu den Lichtern
kommen in einem zweiten Lauf (`SkinAngles`), auch dort ein Befehl für alle vier.
`SetupJoints` rechnet die Matrizen der Gelenke spaltenweise genauso.

Verglichen mit der alten Rechnung im selben Programm: 1,1 Mio. Punkte, kein
Unterschied. `demo_mc_underground`, zwei Zombies direkt vor dem Spieler, Mess-Build
in Flycast, je 60 Bilder:

| | vorher | nachher |
|---|---|---|
| Figuren zeichnen, pro Bild | 7,2–8,5 ms | 6,6–7,6 ms |
| am Ende, beide Zombies nah | 8,1–8,2 ms | 6,9–7,1 ms |

Die Kollisionsabfragen machen hier noch rund 6 % aus. Vorausladen der Gewichte
(`pref`) ist eingebaut, der Nutzen zeigt sich erst auf echter Hardware: Flycast
bildet den Cache nicht ab.

## Koop: beide Bildhälften teilen sich die Figuren

Beide Spieler sehen oft dieselben Figuren. Was die obere Hälfte an Punkten und
Farben berechnet, übernimmt die untere: Vor der Division durch die Tiefe folgt der
Platz auf dem einen Bild mit einer Matrix aus dem auf dem anderen, ein `ftrv` je Punkt
(`ShareFigures`, `TakeShared`, 96 KB, nur zu zweit belegt). Dazu gehen Figuren früher
auf die gröbere Fassung, und das Relief auf ihnen entfällt.

Mess-Build in Flycast, je 60 Bilder, Zeit pro Bild:

| | vorher | nachher |
|---|---|---|
| `demo_mc_underground`, zwei Zombies direkt davor | 41,5 ms | 31,8 ms |
| `demo_mars_city2`, Halle | 36,7–37,6 ms | 32,7–35,4 ms |

Verworfen: die Bodensuche der Schatten für die zweite Hälfte merken (0,1 ms) und eine
noch gröbere Karte (kein Gewinn, andere Schattierung).

Das Bild der oberen Hälfte (300 KB Videospeicher) bleibt in Zwischensequenzen belegt.
Freigegeben fand es danach im Intro keinen zusammenhängenden Platz mehr.

## Hangar am Ende des Intros

Die teuerste Stelle der Demo: rund 23.000 Dreiecke je Ansicht. Mess-Build in Flycast,
Zeit pro Bild nach einem ganzen Durchlauf des Intros:

| | vorher | nachher |
|---|---|---|
| allein | 77 ms | 68 ms |
| zu zweit | 241 ms | 112 ms |

Der Wert 241 ms täuscht: Zu zweit war der Grafikspeicher voll, und KallistiOS meldete
das bis zu 18-mal pro Bild über die serielle Schnittstelle. Normale Discs schalten sie
ab. Der Fehler selbst war echt, Texturen und die Zahlen der Anzeige fehlten.

- **Voller Grafikspeicher:** Die größten Texturen verlieren ihre feinste Stufe
  (`ShrinkTextures`), bis wieder Platz ist. Bilder der Anzeige und der Monitore nicht.
- **Nebel:** Eine Farbe je Bild mischt die PVR (`FOG_BLENDED`).
- **Statische Modelle:** Beim Ablegen im Grafikspeicher entstehen Strips
  (`StripMaker`). Modelle 25,5 → 21,8 ms zu zweit.
- **Polygon-Header** bleiben von Bild zu Bild erhalten (`headers`), zu zweit 2,5 ms.
- **Partikel:** Stufen, die ganz außerhalb des Bildes liegen, entfallen
  (`StageCulled`), 6,7 → 4,0 ms. Die Ausdehnung aus der Engine taugt dafür nicht, sie
  beruht auf einem einzigen Partikel. Ein Prüf-Build fand unter 13.181 aussortierten
  Stufen keine mit sichtbarem Partikel.
- **Anzeige zu zweit:** Eine Aufzeichnung gilt mindestens drei Bilder, 4,8 → 3,3 ms.

Verworfen: die Dekoration der Karte zusammenfassen (`--statics`). Das bringt hier nur
2 % und kostet 390 KB freien Grafikspeicher. Auch gröbere Modelle lohnen nicht, die
Vorlagen haben kaum Dreiecke übrig.

### Der Hangar im Intro war fast leer

Dach, Fels, Türme, Kisten und Lampen fehlten bei der Landung. Zwei Ursachen:

- **Nachladen in einer Zwischensequenz:** Dann denken nur Entities, die zu ihr gehören
  (`idGameLocal::RunFrame`), und erst dabei melden sie sich beim Renderer an. Auf dem PC
  ist die Karte vorher ganz geladen. `idSegments` holt das jetzt nach: anmelden, drei
  Schritte für Figuren (sonst Grundhaltung), zehn für bewegliche Kisten.
- **Ein Licht für das ganze Modell:** Es galt an der Mitte des Modells, beim Fels weit
  unter der Halle. Feste Modelle ab 400 Einheiten haben jetzt Licht je Eckpunkt aus dem
  Konverter (`large_models` in `world.py`, 24 KB für `demo_mars_city1`).

Das vollständige Bild kostet Tempo: Die 35 Sekunden im Hangar zeigen in Flycast rund 31
statt 40 verschiedene Bilder pro Sekunde (gezählt in der Aufnahme).

### Zweiter Durchgang: Spiellogik und ferne Kleinteile

Zu zweit 112 → 104 ms, allein 68 → 67 ms. Rund 70 % der Spiellogik waren die beiden
Spieler selbst, je knapp 2 ms pro Schritt, auch im Stehen:

- **Munitionsanzeige:** Jeder Schritt setzte ihre Werte (0,5 ms), das Zeichnen der
  Anzeige danach noch einmal. Jetzt nur noch dort.
- **Fußstellung, Kopfgelenke und der Ort für die Gegner-KI** entstehen nur im letzten
  Schritt vor dem Bild, wie bei den Gegnern schon länger.
- **Bodenprüfung im Stehen:** einmal statt zweimal pro Bild.
- **Ferne Kleinteile, nur zu zweit** (`r_dcSmall`, 0 schaltet es ab): Gegenstände unter
  10 Pixel Radius und Stücke der Karte unter 4,5 entfallen. Lampen, Bildschirme und
  Figuren bleiben. Rund 2,5 ms. Mit 12 Pixeln fehlten sichtbar Fässer, und größere
  Schwellen für die Karte rissen Löcher in ferne Decken.

### Kämpfe zu zweit

Zwei Räume mit nachrückenden Gegnern, automatische Spieler, je Stand vier Kämpfe mit
verschiedenem Beginn (Flycast, nicht auf echter Hardware gemessen):

| Mittel im Kampf | Vorher | Nachher |
|---|---|---|
| `demo_mc_underground`, voll | 8,6 Bilder/s | 11,8 Bilder/s |
| `demo_mars_city2`, mittel | 20,9 Bilder/s | 21,7 Bilder/s |

Einzelne Kämpfe weichen um ein Drittel davon ab, weil jeder anders verläuft. Der zweite
Raum ist damit praktisch gleich geblieben.

- **Längere Schritte bei Rückstand:** Ab 3 Takten Rückstand (20 Bilder/s und weniger)
  rechnet die Spiellogik Schritte von 50 statt 33 ms. Zu sehen ist ohnehin nur der letzte
  Schritt vor dem Bild. Allein bleibt es bei 16 ms.
- **Kollision:** `TranslateTrmThroughPolygon` sucht den Zustand von Kanten und Ecken einmal
  pro Polygon statt bei jedem Zugriff und hört auf, sobald alle Ecken außen an einer Kante
  vorbeigehen. Rund 20 % schneller, auf dem PC gemessen. `DC_TRACETEST` liefert dieselben Prüfsummen wie zuvor.
  Das hilft auch allein.
- **Trümmer:** zu zweit höchstens 4 Hülsen und Splitter (sonst 8) und 6 Fleischstücke.
- **Bildschirme:** zu zweit mindestens drei Bilder lang gültig. Ihre Wartezeit zählt in
  Spielzeit, bei langsamen Bildern war sonst in jedem einer fällig.

Verworfen: Figuren zu zweit noch gröber (`r_dcCoarse 3`). Das spart 1,6 ms, und Gesichter
werden sichtbar kantig.

Falle beim Messen: KOS schreibt für jede vergebliche Suche im Videospeicher eine Zeile auf
die serielle Leitung, je 6 ms. Auf Test-Discs gab das Bilder von über 400 ms. `AllocVideo`
schaltet das ab; fertige Discs haben keine serielle Ausgabe.
