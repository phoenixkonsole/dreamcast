# PureReality

Eine eigene Laufzeit für die Dreamcast, die Inhalte und Blueprint-Bytecode von Spielen mit der Unreal Engine 4
ausführen soll, dazu ein Konverter für den PC. Sie ist allgemein gehalten und nicht für ein bestimmtes Spiel gemacht.
PureReality ist ein unabhängiges Projekt ohne Verbindung zu Epic Games und enthält keinen Code der Unreal Engine.

**Stand: Der Disc Creator macht aus einem Level deines eigenen, unverschlüsselten Spiels eine Disc. Dort erlebst du einen Tag mit Arbeit,
Laden, Schubladen, Übungskampf, schnellen Tastenfolgen, Vorspann, Tasche und Musik. Diese Handlung, ihre Leute und Texte gehören zu
PureReality. Von Hand geht mehr: Ein Level läuft dann mit den eigenen Blueprints des Spiels (siehe „Das eigene Spiel“). Geprüft im
Emulator, noch nicht auf der echten Konsole.**

- Du brauchst deine eigenen Spieldateien. Hier liegen keine, und keine werden geladen.
- Verschlüsselte Pakete werden gemeldet, nicht geöffnet.
- Was ein Spiel in C++ macht, steckt in seinem Programm und nicht in den Daten. Dafür gibt es eine eigene kleine Sprache (siehe „Logik ergänzen“),
  geschrieben werden muss dieser Teil für jedes Spiel von Hand.

| Schritt | Inhalt | Stand |
|---|---|---|
| 1 | Pakete lesen, Inhalt und Anteil der Logik zeigen | fertig, Grenzen siehe unten |
| 2 | Interpreter für den Bytecode, zuerst am PC | läuft, viele Funktionen der Engine fehlen noch |
| 3 | Konverter für Modelle, Texturen, Animationen, Töne | läuft mit 4.11, 4.12, 4.15, 4.21 und 4.24 bis 4.27, Grenzen siehe unten |
| 4 | Laufzeit auf der Dreamcast, Einbau in den Creator | läuft im Emulator und im Creator, echte Konsole offen |

## Eine Disc machen

    python tools/gdicreator/gdicreator.py ORDNER_DES_SPIELS --purereality ZIEL [--maps LEVEL] --gdi --cdi

Dasselbe geht im Fenster des Creators unter „PureReality“. Ohne `--maps` nimmt er das größte Level, das kein Menü ist. `convert/choose.py` sucht
von selbst eine Stelle mit genug Boden, zuerst am Startpunkt des Spiels, und bis zu zwei erwachsene Figuren mit Bewegungen zum Stehen und
Gehen. Passt alles nicht in den Speicher, wird der Ausschnitt kleiner. Kinderfiguren bleiben draußen, denn hier wird auch gekämpft.
Ist der Creator auf Englisch gestellt, sprechen auch die Leute Englisch.

| Taste | Unterwegs | Im Kampf | Im Menü |
|---|---|---|---|
| Stick | gehen | nähern, ausweichen | |
| Steuerkreuz | | | auswählen |
| **A** | ansprechen, suchen | Schlag | nehmen |
| **B** | gedrückt: laufen | | zurück |
| **X** | essen | Tritt | |
| **Y** | | Wurf, geht durch die Deckung | |
| **Start** | Tasche | | |
| **R** | Kamera (mit **L**) | decken | |

Zweimal schlagen und dann treten ergibt einen Drehtritt. **L** und **Y** zusammen zeigen Messwerte.

## Das eigene Spiel

Hier laufen die Blueprints des Spiels selbst: Steuerung, Gegner, Punkte, Menüs. Noch von Hand und nicht im Disc Creator.

    python purereality/convert/game.py SPIEL LEVEL map1                       macht map1.prs (Bild) und map1.prg (Logik)
    make -C purereality/dc live-disc SCENE=/pfad/map1.prs LOGIC=/pfad/map1.prg
    make -C purereality/dc live-disc LEVELS="--level Menu /pfad/menu --level Map1 /pfad/map1"      mehrere Level, das erste beginnt

Ergebnis: `build/purereality/live/gdi/disc.gdi`. Was fehlt oder ersetzt wurde, steht in der Ausgabe von `game.py` und auf der Konsole.

| Spiel | Version | Was im Emulator läuft |
|---|---|---|
| Billie Bust Up, frühe Demo | 4.15 | Menü, Start ins Level, Laufen, Springen, Fässer, Sammelstücke mit Zähler, Gegner, Pausenmenü |
| Sword With Sauce, Alpha | 4.11 | Hauptmenü mit Auswahl, Start ins Level, Schwertkampf, Waffen aufheben, Gegner mit Wegsuche, Blut, Tod |
| Porcelain Tears | 4.27 | Hauptmenü, Start ins Level, Hütte und Umgebung, Funkgerät, Musik, Tageszeiten, Taschenlampe, Blitze |

- **Gehen und Fallen:** Die Wegekarte entsteht beim Laden aus dem Boden. Besiegte fallen mit Gelenken zusammen, wenn das Spiel es verlangt
- **Level, die andere laden:** Sie kommen alle in dieselbe Datei und werden zur Laufzeit ein- und ausgeblendet. Lichtlevel ändern die Tageszeit
- **Musik:** Lange Töne liegen als `map1.music/*.PRM` neben den beiden Dateien und kommen von der Disc, dafür braucht es `ffmpeg`. Es läuft immer
  nur einer, der längste. Kurze Schleifen bleiben im Speicher des Tonchips
- **Tasten:** Spiele ohne Gamepad bekommen eines: WASD wird der Stick, der Rest kommt auf freie Knöpfe. Reichen sie nicht, zählt **Start gedrückt
  halten** als zweite Ebene. Welche Taste wo liegt, steht in der Ausgabe
- **C++:** Was ein Spiel in eigenem C++ rechnet, steht nicht in den Daten und kann nicht umgewandelt werden. `game.py` zählt diese Funktionen auf,
  `vm/logic.py --template` macht daraus ein Gerüst, und `game.py ... --logic DATEI.prl` nimmt das Ausgefüllte dazu. Die drei Spiele oben
  brauchen das nicht, bei großen Spielen ist es viel Arbeit

Grenzen: Strahlen-Partikel fehlen. Oberflächen, deren Farbe das Original erst berechnet, bleiben zum Teil grau. Lampen aus nachgeladenen Leveln
leuchten immer. Meist sind es 20 bis 30 Bilder pro Sekunde; ein volles Level mit 34 Gegnern liegt bei 20 bis 25
und stockt in einzelnen Momenten, dichter Wald kurz nach einem Schwenk bei 15. Geprüft sind einzelne Level und Abläufe, keines der
Spiele von Anfang bis Ende. Auf der echten Konsole ist nichts davon gelaufen.

## Analyse

Braucht nur Python ab 3.10. Verändert und entpackt nichts.

    python purereality/scan/ue4scan.py ORDNER_DES_SPIELS --json bericht.json

Die Ausgabe zeigt:

- **Contents:** Arten von Inhalten mit Anzahl und Größe
- **Logic as bytecode:** Blueprint-Klassen, Funktionen und Menge des Codes, den ein Interpreter ausführen könnte
- **Logic in C++:** Klassen und Funktionen des Spiels, die die Daten aufrufen, die aber nur im Programm stehen. Sind es viele,
  eignet sich das Spiel schlecht. Wie viel C++ insgesamt im Programm steckt, zeigen die Daten nicht
- **Not read:** was nicht gelesen wurde und warum

### Grenzen

- Liest `.pak` Version 1 bis 11 mit Zlib oder Gzip und lose `.uasset`/`.umap`. Oodle, IoStore (`.utoc`/`.ucas`) und die
  Unreal Engine 5 gehen nicht
- Geprüft an 59 einzelnen echten Paketen und an zwei ganzen gepackten Spielen (CARLA 0.9.5 mit 4.21 und `.pak` der Unreal Engine 4.12:
  [UE4-SteamVR-Fundamentals](https://github.com/1runeberg/UE4-SteamVR-Fundamentals), MIT). `.pak` ab 4.22 bisher nur an selbst erzeugten

## Interpreter

Führt Funktionen von Blueprint-Klassen am PC aus. Er ist das Vorbild für die spätere Fassung auf der Dreamcast: Er soll
stimmen und nachprüfbar sein, nicht schnell.

    python purereality/vm/bprun.py SPIEL.pak                                Klassen und Funktionen zeigen
    python purereality/vm/bprun.py SPIEL.pak KLASSE FUNKTION --code         eine Funktion zerlegt zeigen
    python purereality/vm/bprun.py SPIEL.pak KLASSE FUNKTION [WERTE] --lenient --time 5

Ohne `--lenient` hält er an, sobald eine Funktion der Engine oder des Spiels fehlt. Mit `--lenient` zählt er sie und
rechnet mit einem leeren Ergebnis weiter.

- **Kann:** Variablen und Startwerte, Schleifen, Sprünge, Aufrufe, Ausgabeparameter, Strukturen, Arrays, Casts, Ereignisse mit
  Empfängern, `Delay`, Timer und die häufigsten Funktionen für Zahlen, Text, Vektoren und Arrays (`vm/natives.py`)
- **Fehlt:** Bild, Ton, Animation und Physik, viele Bibliotheksfunktionen, Startwerte in der
  Kurzform (siehe Konverter), Interfaces hier nur ohne Prüfung. `SwitchValue` ist eingebaut, aber nicht eigens getestet
- **Geprüft:** Jede Funktion speichert ihre Länge auf der Disc und im Speicher. Bei allen 428 Funktionen aus echten Paketen
  kommen beide Zahlen genau heraus. Was die Befehle tun, prüfen die Tests an selbst erzeugten Klassen; ein Vergleich mit der
  Unreal Engine selbst steht noch aus

## Spielwelt

`vm/world.py` gibt den Blueprints eine Welt: Actors mit Position und Drehung, Schritte pro Bild, Eingaben, Berührungen und Wände.
Von oben gesehen ist alles ein Kreis oder ein Rechteck, dazu kommt auf Wunsch das Bodenraster eines umgewandelten Levels. Bei Aktionen
unterscheidet sie Drücken und Loslassen nicht.

**Morgenau** ist ein kleines Dorf zum Ausprobieren, mit Uhr, Bewohnern mit Tagesablauf, Gesprächen je nach Zeit und Ort und einem
Botengang. Ihr Verhalten ist Bytecode, geschrieben mit `vm/assembler.py`. Dorf, Figuren und Texte sind eigens erfunden.

    python purereality/demo/morgenau.py                    spielt einen Morgen vor und zeigt die Gespräche
    python purereality/demo/morgenau.py --gif dorf.gif     dasselbe als Bild von oben (braucht Pillow)

## Logik ergänzen

`vm/logic.py` übersetzt eine kleine Sprache, die wie Python aussieht, in denselben Bytecode, den die Spiele mitbringen. Damit schreibt man,
was im Original in C++ steckt, ohne an der Laufzeit etwas zu ändern. `demo/alltag.prl` ist ein ganzes Beispiel.

    python purereality/vm/logic.py SPIEL.pak --template LOGIK.prl       Gerüst mit den C++-Klassen und Funktionen, die die Daten aufrufen
    python purereality/vm/logic.py LOGIK.prl                            prüfen
    python purereality/vm/bprun.py SPIEL.pak KLASSE FUNKTION --logic LOGIK.prl

Das Gerüst enthält Namen und leere Funktionen. Was sie tun sollen, weiß es nicht. Eigene Welten laufen so im Emulator; ein
vollständiges fremdes Spiel mit ergänzter C++-Logik ist noch nicht gelaufen.

## Konverter

    python purereality/convert/convert.py SPIEL check                  versucht alles und sagt, was nicht lesbar ist
    python purereality/convert/convert.py SPIEL list [WORT]            Level, Figuren, Bewegungen, Modelle, Töne
    python purereality/convert/convert.py SPIEL scene SCENE.PRS --level NAME --at X,Y,Z --radius METER --figure FIGUR,STEHEN,GEHEN
    python purereality/demo/alltag.py SCENE.PRS WORLD.PRB              Bewohner und Alltag für dieses Level, --play spielt es am PC durch
    make -C purereality/dc play-disc SCENE=/pfad/SCENE.PRS WORLD=/pfad/WORLD.PRB     build/purereality/play/purereality.cdi und gdi/disc.gdi

`SPIEL` ist eine `.pak` oder ein Ordner. Braucht numpy und Pillow, für Töne ffmpeg. `WORLD` kann fehlen, dann laufen nur
Passanten umher. Was aus einem fremden Spiel umgewandelt wurde, bleibt bei dir: Weitergeben darfst du es
nur, wenn die Lizenz des Spiels es erlaubt.

- **Texturen:** DXT1, DXT3, DXT5, BC4, BC5, BGRA und Graustufen. Sie werden quadratisch und bekommen Mipmaps.
  Jede beginnt klein, dann verteilt `convert/share.py` den freien Grafikspeicher (knapp 3 MB) dorthin, wo man es am meisten sieht: auf große,
  nahe Flächen, Figuren und Waffen, bis 512 × 512. `--size` begrenzt es. Beim Laden gehen Texturen und Töne von der Disc direkt in den
  Grafik- und den Tonchip und belegen keinen Hauptspeicher
- **Relief und feine Schatten:** Aus Normal- und AO-Texturen rechnet `convert/relief.py` Vertiefungen, Kanten und Schatten in die Farben. Beim
  Spielen kostet das nichts. Die Richtung des Lichts ist darin fest
- **Festes Licht:** Bringt ein Level Lichtkarten mit (bis 4.14 im Level, später in `NAME_BuiltData`), gibt `convert/baked.py` jedem Eckpunkt elf
  Stufen Helligkeit mit, auch den Schatten der Sonne. Große Flächen bekommen dafür mehr Punkte. Tageszeit und Lampen kommen im Spiel dazu
- **Nachbau sehr feiner Level:** Mit `--photos` rechnet `convert/photo.py` Level um, die für die Konsole viel zu fein sind, zum Beispiel CARLA
  Town10HD mit 4,7 Millionen Dreiecken in einem Ausschnitt. Der Disc Creator nimmt den Weg von selbst, sobald ein Ausschnitt über 1,5 Millionen
  Dreiecke hat.
  - **Häuser und Autos** sind die vereinfachten Originale mit ihren eigenen Texturen (`convert/lean.py`). Nahe Hausteile lädt die Konsole erst
    von der Disc, wenn jemand in die Nähe kommt. Ferne Häuser sind Bilder des Originals auf einfachen Körpern, man sieht sie bis 600 m weit
  - **Lack und Glas** spiegeln von Nahem Himmel, Häuserzeile und Straße. Das Spiegelbild ist erfunden, nicht die echte Umgebung
  - **Texturen** liegen klein im Speicher. Was nahe ist, kommt in bis zu 1024 × 1024 Punkten von der Disc (`dc/fine.h`)
  - **Licht:** Für neun Tageszeiten ist ausgerechnet, wohin die Sonne scheint. Die Konsole blendet von einer zur nächsten, auch bei den Schatten
    auf dem Boden
  - **Baumkronen** bestehen aus Büscheln ihrer eigenen Zweige
  - **Gemessen:** Town10HD brauchte auf vier Kernen knapp 6 Minuten und höchstens 3,6 GB Arbeitsspeicher. In Flycast läuft es mit 13 Personen
    mit 24 bis 45 Bildern pro Sekunde, meist um 27
- **Modelle:** alle Detailstufen, genommen wird die erste mit höchstens `--triangles` Dreiecken
- **Figuren:** Punkte mit bis zu vier Knochen, Skelett, Bewegungen mit Zwischenbildern
- **Töne:** OGG, wird zu ADPCM mit einem Kanal, höchstens 65472 Werte lang (3 Sekunden bei 22050 Hz)
- **Level:** aufgestellte Modelle mit Lage und Material, auch viele gleiche in einem Actor, Landschaften, eine Sonne, der Startpunkt und
  ein Raster, auf dem man gehen kann

Ganze Level sind zu groß. `--level NAME --at X,Y,Z --radius METER` nimmt einen Ausschnitt. `--figure FIGUR,STEHEN,GEHEN` geht mehrmals,
`--triangles` und `--figure-triangles` begrenzen die Modelle. Zu feine Modelle vereinfacht `convert/shrink.py`, für die Ferne noch stärker.

Grenzen:

- **Materialien:** Berechnete Farben sind in Shader übersetzt und stehen nicht in den Daten. Solche Flächen werden grau und gemeldet.
  `--instead MATERIAL=RRGGBB` oder `--instead MATERIAL=TEXTUR` ersetzt sie von Hand
- **Versionen:** Gelesen wurden ein ganzes Spiel mit 4.12, die Fahrsimulatoren [CARLA](https://github.com/carla-simulator/carla) 0.9.5 (4.21),
  0.9.9.4 (4.24) und 0.9.12 (4.26) und [AirSim](https://github.com/microsoft/AirSim) 1.5.0 (4.25) und 1.8.1 (4.27). Level mit Figuren
  aus 4.24, 4.26 und 4.27 laufen im Emulator; bei 4.25 gab es keine Figur im Spiel, dort ist nur das Lesen geprüft. Die Kurzform für Werte
  ohne Namen („unversioned properties“, in 4.25 bis 4.27 wählbar) geht nicht und wird gemeldet
- **Landschaften:** Mehrere Schichten werden zu einer, meistens Gras
- **Festes Licht:** Es sitzt in den Eckpunkten, scharfe Schattenränder werden weich. Die Farbe des Lichts fällt weg, ebenso das Licht auf Gras und
  anderen Dingen, die viele Male in einem Actor stehen. Wandert die Sonne im Spiel, bleiben ihre festen Schatten stehen
- **Fehlt:** Partikel, Zwischensequenzen und Musik des fremden Spiels
- **Aussehen:** Von Nahem bekommt eine Figur mehr Dreiecke, vor allem Gesicht und Augen. Wimpern fallen weg. Haare aus vielen Karten wirken
  weiterhin grob, in der Ferne tauchen Dinge sichtbar auf
- **Gemessen in Flycast** mit sechs Personen, je ein ganzer Tag mit Kampf und Laden: CARLA Town02 (4.24, 70 m, 3,1 MB) meist um 30 Bilder pro
  Sekunde, im schlechtesten Abschnitt 23; Town10HD (4.26, 50 m, 5,3 MB) um 22, schlechtestens 17; AirSim (4.27, 5,1 MB) um 23,
  schlechtestens 21. Bis zu 69000 Eckpunkte, der Interpreter braucht 1,9 ms je Bild. Die Konsole wird eher langsamer sein als der Emulator

CARLA und AirSim dienen nur zum Testen und liegen nicht hier. Der Code beider steht unter MIT, die Inhalte von CARLA unter CC-BY: Wer Bilder oder
Umgewandeltes davon weitergibt, muss CARLA nennen.

## Alltag

`demo/alltag.prl` ist die Handlung, `demo/alltag.py` setzt sie in ein beliebiges umgewandeltes Level und sucht auf dem Raster passende Plätze:

- ein Vorspann mit Kamerafahrt und Untertiteln
- Arbeit: jeden Morgen ein Paket, für das es Münzen gibt; ein Laden mit Auswahl; Essen bringt die Kraft zurück, die beim Laufen sinkt
- eine Kommode, deren Schubladen man einzeln öffnet, und eine Tasche für alles Gefundene
- rutschende Kisten: fünf Tasten, jede rechtzeitig, bei einem Fehler von vorn
- ein Übungskampf mit Schlag, Tritt, Wurf, Deckung und Drehtritt; Üben macht stärker
- Himmel, Laternen und Musik folgen der Uhr (`demo/music.py`, eigene Stücke, CC0)

`alltag.py SCENE.PRS --play` spielt einen Tag am PC durch. Die Gesten rechnet `dc/act.c` aus den Knochen, egal aus welchem Spiel die Figur stammt.

## Was Spiele zum Erkunden brauchen

Aus Testberichten zu Shenmue III gesammelt, als Liste allgemeiner Fähigkeiten der Laufzeit. Figuren, Texte und Abläufe des Spiels gehören nicht
hierher.

| Fähigkeit | Stand |
|---|---|
| Umherlaufen, Kamera, Ansprechen auf Knopfdruck, Tag und Nacht | läuft, auch in umgewandelten Leveln |
| Bewohner, die Auskunft geben und zu anderen schicken | läuft in Morgenau, einfach |
| Geld, Läden, Tausch | läuft in Alltag |
| Inventar | läuft in Alltag; Tabellen des Spiels (DataTable) offen |
| Arbeit gegen Lohn, jeden Tag neu | läuft in Alltag als Botengang |
| Übungen, Fertigkeiten mit Stufen | läuft in Alltag, eine Übung |
| Ausdauer, die beim Laufen sinkt und durch Essen steigt | läuft in Alltag |
| Kampf mit mehreren Tasten, Blocken und Übungsstufen | läuft in Alltag |
| Kurze Tastenfolgen, die bei einem Fehler neu beginnen | läuft in Alltag |
| Schubladen und Gegenstände untersuchen, Sammeln | läuft in Alltag |
| Zwischensequenzen mit Kamera und Untertitel | läuft in Alltag, ohne Sprachaufnahmen; die des Spiels offen |

Shenmue III selbst: Nach einem [Beitrag im GOG-Forum](https://www.gog.com/forum/shenmue_iii/guide_how_to_create_mods_for_shenmue_3) nutzt es
die Version 4.20, und Werkzeuge verlangen für seine Archive einen AES-Schlüssel. Verschlüsselte Archive öffnet PureReality nicht.

## New York

Die ganze Stadt New York, aus den amtlichen Karten der Stadt: 1,08 Millionen Häuser mit ihren echten Umrissen, Höhen und Dachstufen, alle Straßen
mit Breite, Spuren und Fahrtrichtung, Parks, Ufer, Straßenbäume und das Gelände, dazu acht Hängebrücken mit Türmen und Seilen und die Freiheitsstatue. Man fliegt über die Stadt, läuft durch belebte Straßen,
steigt in jedes Auto ein und fährt. Die Stadt liegt in Quadraten von 256 m auf der Disc und wird unterwegs nachgeladen, es gibt keine Ladepausen und keine Grenze.

    pip install numpy scipy shapely mapbox_earcut pillow
    python purereality/newyork/sources.py karten/                  lädt die Karten (rund 1,5 GB) und liest sie ein
    python purereality/newyork/town.py karten/ stadt/              CITY.DAT und CITY.IDX; --only=X0,Y0,X1,Y1 nimmt nur einen Teil (Meter ab Times Square)
                                                                   --liberty=statue.glb stellt die Freiheitsstatue als Scan auf, ohne bleibt sie ein Stapel Scheiben
    python purereality/newyork/faces.py karten/ stadt/             FACES.DAT: Fassaden bei Tag und bei Nacht
    python purereality/convert/cast.py SPIEL stadt/cast            Autos, Passanten und Bäume aus einem Spiel mit Unreal Engine 4, geprüft mit CARLA
    make -C purereality/dc city-disc CITY=$PWD/stadt               purereality.cdi und gdi/disc.gdi

Steuerung: **START** überspringt den Flug und öffnet später die Liste der Orte, **A** steigt ein und aus, **B** rennt oder hupt, **Y** startet die Drohne oder wechselt im Auto
die Sicht, **X** stellt die Uhr drei Stunden weiter. Im Auto **R** Gas, **L** Bremse.

- **Was echt ist:** Lage, Umriss und Höhe jedes Hauses, seine Dachstufen, das Straßennetz, Bäume und Gelände. **Was nicht echt ist:** die Fassaden. Sie werden
  nach Baujahr, Nutzung und Höhe aus 25 Arten gewählt, die Stadt gibt dazu keine Bilder heraus. Läden und ihre Namen sind erfunden, auch Ampeln, Laternen und Zebrastreifen stehen nach Regeln.
  Von den Hängebrücken kennen die Karten nur die Fahrbahn, Türme und Seile sind nach den echten Spannweiten und Höhen gebaut. Queensboro Bridge, Hell Gate Bridge und Bayonne Bridge haben noch keinen Aufbau.
- **Quellen:** [NYC Open Data](https://opendata.cityofnewyork.us/) und das 3D-Modell der Stadt (laut der Stadt ohne Einschränkungen nutzbar, es gelten die Bedingungen von nyc.gov), Fassaden,
  Böden und der Himmel, der sich in Fenstern und Wasser spiegelt, von [ambientCG](https://ambientcg.com/) und [Poly Haven](https://polyhaven.com/) (CC0). Autos, Passanten und Bäume aus [CARLA](https://carla.org/) (CC-BY 4.0) müssen auf einer weitergegebenen Disc genannt werden.
  Ebenso der Scan der Statue: [Statue of liberty](https://sketchfab.com/3d-models/statue-of-liberty-04a8e7b1ba9142ba8cebc6108cd5bb97) von Dystopia (CC-BY 4.0), Bartholdis eigene Bronze im Pariser Jardin du Luxembourg.
  Nichts davon liegt im Repository.
- **Aufbau:** `newyork/sources.py` lädt, `features.py` liest Häuser und Gelände, `town.py` schneidet die Quadrate, `looks.py` macht Fassaden, Böden und Wasser, `marks.py` Brücken und Statue. Auf der Konsole zeichnet `dc/town_draw.h`, `dc/city.c` spielt.

## Dreamcast

`vm/bundle.py` löst Klassen, Namen und Bytecode am PC auf und schreibt alles in eine kleine Datei. `dc/pr.c` führt sie aus, in einfachem
C für die Konsole und für Tests am PC. `dc/main.c` zeigt Morgenau in 3D, `dc/play.c` umgewandelte Level (`scene.c` liest, `stage.c` zeichnet). Was der Interpreter in C nicht kann, lehnt `bundle.py` mit
einer Meldung ab.

    source $KOS_BASE/environ.sh
    make -C purereality/dc disc             build/purereality/purereality.elf, purereality.cdi und gdi/disc.gdi
    make -C purereality/dc PILOT=1          spielt von selbst, für Bilder und Messungen
    python purereality/dc/tests/shots.py build/purereality-pilot/purereality.elf bilder/

Steuerung in Morgenau: Stick oder Steuerkreuz laufen, **A** ansprechen, **L** und **R** Kamera drehen, **X** halten lässt die Zeit schneller vergehen.

- **Geprüft:** Die Programme aus den Tests ein ganzer Morgen im Dorf und der Alltag auf unebenem Boden ergeben in C und in Python dasselbe (`vm/tests/test_dc.py`)
- **Morgenau in Flycast:** 60 Bilder pro Sekunde, 0,4 ms je Bild für den Interpreter, 3,2 ms für die Figuren, 8 bis 10 ms für das Zeichnen,
  rund 100 KB vom Heap. Der Emulator bildet Speicherzugriffe nicht genau nach, die Konsole wird langsamer sein
- **Fehlt in Morgenau:** Ton, Speichern, umgewandelte Modelle und Animationen, Actors während des Spiels erzeugen, deutsche Texte

Die Texturen stammen aus `spaltzeit/art` (CC0, siehe `spaltzeit/CREDITS.md`).

Nach Änderungen an der Laufzeit oder der Musik: `make -C purereality/dc creator`, das legt beides in den Disc Creator.

Tests: `python -m pytest purereality/scan/tests purereality/vm/tests purereality/convert/tests purereality/newyork/tests`. Mit `PUREREALITY_GAME=spiel.pak` wird auch jeder
Inhalt eines ganzen Spiels gelesen.
