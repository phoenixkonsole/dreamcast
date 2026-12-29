# Redline Atlas

Ein eigenes Rennspiel für die Dreamcast: drei Strecken, drei Autos, sechs Wagen am Start, dazu Tag, Dämmerung und Nacht.
Dazu Verkehr, Polizei und ein Road Book mit 24 Prüfungen, Preisgeld und Garage, auf Deutsch oder Englisch. Engine, Fahrphysik, Gegner, Regeln, Menüs,
Musik, Strecken und Autos stammen aus diesem Projekt.

Strecken, Himmel, Autos, Klänge, Musik, Sprache, Filme und Bilder der PC-Rennspiele **Need for Speed II, II SE, III und Brennender Asphalt** kannst du
aus deiner Kopie oder deren Demo mit auf die Disc nehmen. Der Image Creator lädt die kostenlosen Demos von II SE und III auf Wunsch selbst.
Gestartet wird daraus nichts. Redline Atlas ist kein Nachbau dieser Spiele und kein Produkt von Electronic Arts.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Redline Atlas“:

```sh
python tools/gdicreator/gdicreator.py --redline ZIEL                       # dazu Strecken, Auto und Klänge aus zwei Demos
python tools/gdicreator/gdicreator.py --redline ZIEL --without-demos       # nur die eigenen Inhalte
python tools/gdicreator/gdicreator.py /ordner/mit/demo.zip --redline ZIEL  # dazu deine Dateien
```

Der Ordner darf das installierte Spiel, die entpackte Demo oder deren ZIP enthalten. **Discs mit fremden Spieldaten sind
nur für dich**, gib sie nicht weiter.

Selbst übersetzen, mit KallistiOS:

```sh
make -C redline                               # build/redline/redline.cdi und gdi/
make -C redline GAMES="/ordner/mit/demo"      # mit deinen Dateien
make -C redline test                          # Simulation auf dem PC
python -m pytest redline/tests                # Konverter
```

## Steuerung

| | |
|---|---|
| Stick, Steuerkreuz | lenken |
| R oder A | Gas |
| L | Bremse, rückwärts |
| B | Handbremse, zum Driften |
| X | zurückschauen |
| Y | Kamera (von innen mit Rückspiegel), mit importiertem Armaturenbrett auch das Cockpit; in der Autowahl das Datenblatt |
| Steuerkreuz unten, oben | nur auf Streife: Nagelstreifen legen, Hubschrauber rufen |
| Start | Pause |

In den Menüs: Steuerkreuz oder Stick, A wählt, B geht zurück. Die Tastenbelegung steht in den Optionen und im Pausenmenü, dazu die Lenkung des Sticks (normal, sanft, direkt).

## Fahren

Motor mit Drehmomentkurve und Automatik, Gewicht wandert beim Bremsen nach vorn und beim Gasgeben nach hinten, jede Achse hat
ihre eigene Haftung. **Halcyon S** zieht mit den Vorderrädern und schiebt in Kurven nach außen, **Brocken V8** drückt mit dem
Heck, **Mistral R** hat Allrad. Die Handbremse löst das Heck: antippen, gegenlenken, Gas.

## Modi

| | |
|---|---|
| Race | 1 bis 9 Runden gegen fünf Gegner |
| Knockout | der Letzte jeder Runde scheidet aus |
| Time Trial | gegen die eigene beste Runde als Geist |
| Getaway | allein vor der Polizei: Tempo, knappes Überholen und Entkommen geben Punkte |
| Patrol | du bist die Polizei und hältst vier Raser auf, bevor die Zeit um ist |

### Mehrspieler

Zwei bis vier Spieler an einer Konsole, jeder mit eigenem Controller. Zu zweit liegen die Bilder übereinander, ab drei Spielern in den Ecken;
zu dritt zeigt die freie Ecke Karte und Reihenfolge. Im Hauptmenü **Mehrspieler**, dann die Strecke. Auf der nächsten Seite steigt jeder mit A
ein, wählt mit hoch und runter **Raser oder Polizei**, mit links und rechts das Auto, mit Y den Lack und meldet sich mit A fertig.
Sind alle fertig, geht es mit A oder START weiter.

- **Nur Raser**: Rennen oder Knockout, dazu bis zu vier Gegner und auf Wunsch die Polizei der Konsole. Ist der erste Spieler im Ziel, bleibt
  den anderen eine Minute.
- **Verfolgung**, sobald jemand Polizei ist: Die Raser müssen alle Runden schaffen, die Polizei braucht vorher genug Festnahmen. Wie viele,
  hängt von Rasern und Runden ab. Nähe, Rammen, Nägel und Fässer leeren den Balken eines Rasers; ist er leer, steht das Auto fünf
  Sekunden und ist danach kurz sicher. Mit Abstand erholt sich der Balken langsam.
- **Polizei**: Steuerkreuz runter legt Nagelstreifen, hoch ruft den Hubschrauber; der Vorrat gilt für alle Polizisten zusammen. Wer zu weit
  zurückfällt, übernimmt nach fünf Sekunden einen Wagen näher am Geschehen. Sind alle Spieler Polizei, jagen sie Raser der Konsole.
- Y wechselt die Ansicht (nah, fern, Stoßstange). Rückspiegel, Cockpit, Funk und Beifahrer gibt es nur allein. Fällt ein Controller aus, hält das Spiel an.

### Regeln

- **Verkehr** (keiner, wenig, viel) fährt in beiden Richtungen und bleibt nach einem Unfall kurz stehen.
- **Polizei**: Wer zu schnell an einer Streife vorbeifährt, wird verfolgt. Je länger die Jagd, desto mehr Wagen und
  Straßensperren. Wer eingeholt steht, ist gefasst. Im Rennen gibt es Strafzettel, beim dritten ist Schluss. Wer lange genug außer Sicht ist,
  ist entkommen.
- **Nagelstreifen**: Wird die Jagd heiß, legt die Polizei Nagelstreifen und lässt an einer Seite eine Lücke. Wer darüberfährt, hat neun
  Sekunden lang platte Reifen: weniger Haftung, weniger Tempo. Auch Gegner und Verkehr trifft es, die Polizei nicht.
- **Hubschrauber**: Er fliegt etwa 45 Sekunden mit. Solange sein Licht auf dir liegt, kannst du nicht entkommen.
  Ab und zu fliegt er voraus und wirft einen kurzen Nagelstreifen ab, bei jedem dritten Mal ein Fass. Das Fass rollt vor dir her und
  explodiert, wenn ein Auto es trifft; das schleudert alle Autos im Umkreis von zehn Metern weg, auch Polizeiwagen.
- **Auf Streife** hast du vier Nagelstreifen und einen Hubschrauber. Ist ein Raser hinter dir, fällt der Streifen gleich hinter dein Auto,
  sonst legen ihn Kollegen vor den nächsten Raser. Dein Hubschrauber wirft Nägel und Fässer vor den Raser, den er verfolgt.
- **Road Book**: 24 Prüfungen in sechs Kapiteln. Medaillen öffnen das nächste Kapitel, Preisgeld kauft Autos und
  Verbesserungen für Motor, Reifen und Getriebe. Das erste Auto ist frei. Importierte Strecken und Autos kommen mit vor.
- **Wetter**: trocken oder Regen, vor dem Rennen wählbar. Regen kostet Haftung, die Autos ziehen Gischt, Lichter spiegeln sich auf der
  Straße, innen laufen Scheibenwischer. Vier Prüfungen im Road Book finden im Regen statt.
- **Licht**: Blendenflecke, wenn die Sonne frei steht, Mond, Sterne um die Scheinwerfer, Spiegelungen im Lack.
- **Musik**: automatisch je nach Modus oder ein festes Stück, importierte Stücke wechseln sich ab.

Jede Strecke geht auch rückwärts. Einstellungen, Bestzeiten und das Road Book kommen auf die Speicherkarte, der Geist bleibt
nur bis zum Streckenwechsel oder Ausschalten.

Die Optionen im Hauptmenü: Sprache, Stimmen, Beifahrer, Lautstärken, Instrumente, Filme, Rückspiegel (nur innen, immer, aus). Beim ersten Start gilt die Sprache der
Konsole. Vor dem Rennen fährt die Kamera einmal ums Auto, jede Taste bricht das ab. Auf den eigenen Strecken drehen sich
Windräder, ein Ballon und ein Schiff ziehen ihre Runden.

## Was der Import kann

| Dateien | Spiel | Stand |
|---|---|---|
| `.frd` mit `.col` und `.qfs`, `car.viv` | III | mit den Dateien einer Demo getestet |
| `.trk` mit `.col` und `.qfs` | II SE | mit den Dateien einer Demo getestet |
| `.trk` mit `.col` und `.qfs`, `.geo` | II | nur mit selbst erzeugten Testdateien |
| `.frd` mit `.qfs`, `car.viv` | Brennender Asphalt | nur mit selbst erzeugten Testdateien |
| `.hrz`, `sky.fsh`, `sfx.fsh`: Horizont, Wolken, Fahrbahnmarkierungen | III | mit den Dateien einer Demo getestet |
| `.hrz` oder `sky.qfs` mit `tr0.ini` | II, Brennender Asphalt | nur mit selbst erzeugten Testdateien |
| `carp.txt` in `car.viv`: Fahrwerte | III | mit den Dateien einer Demo getestet |
| `.bnk`: Motor, Sirene, Reifen, Aufprall, Umgebung, Countdown | III | mit den Dateien einer Demo getestet |
| `speech/*.bnk`: Ansager, Polizeifunk, Lautsprecher, Beifahrer | III | mit den Dateien einer Demo getestet, Englisch |
| `.can`: Kamerafahrten vor dem Start | III | mit den Dateien einer Demo getestet |
| `hud98.fsh`, `dash.qfs`, Autofoto, `fedata`, `.ffn`, `text.ger`: Instrumente, Cockpit, Menübilder, Datenblatt, Schrift, Wörter | III | mit den Dateien einer Demo getestet |
| `sfx.fsh`, `sky.fsh`, `tram??w.bnk`: Licht, Lack, Nagelstreifen, Regengeräusch | III | mit den Dateien einer Demo getestet |
| bewegte Objekte in `.frd` | III, Brennender Asphalt | nur mit selbst erzeugten Testdateien |
| `.tgq` `.tgv` `.tqi` `.uv` `.uv2` `.mad` `.wve` `.dct` `.cmv`: Filme | alle | nur mit einem selbst erzeugten Film in anderem Format |
| `.asf`: Musik | II SE | mit den Dateien einer Demo getestet |
| `.mus` mit `.map` oder `.lin`: Musik | alle | nur mit selbst erzeugten Testdateien |

- Übernommen werden Gelände, Texturen, Markierungen, Himmel, Straßenverlauf, Modelle, Lackfarben, Masse, Höchstgeschwindigkeit,
  Fahrwerte, Klänge und Musik (je Stück bis 110 Sekunden). Autos aus den Ordnern für Verkehr und Polizei fahren auch hier in diesen Rollen.
- Der Hubschrauber ist ein eigenes Modell, in der Demo des dritten Teils gibt es keinen.
- Verkehr, Polizei und Road Book sind eigene Modi mit eigenen Regeln, nicht die der Vorlagen.
- **Menüs**: Aufbau und Bedienung sind eigen, dazu kommen Titelbild, Fotos, Datenblätter, Schrift und Wörter aus deinen Dateien.
- **Sprache**: Wer wann etwas sagt, ist eigene Logik (`src/radio.c`). Gibt es mehrere Sprachen, nimmt der Import Englisch.
- **Filme** entpackt [FFmpeg](https://ffmpeg.org); ohne das Programm auf deinem PC bleiben sie weg. Bis drei Minuten je
  Film, zusammen bis 400 MB, 15 Bilder je Sekunde in 256 × 256 Punkten. Der erste läuft beim Start.
- Nicht übernommen werden Karriere, der Aufbau der Menüs, bewegte Texturen und bewegte Objekte, die nur in der `.col` stehen.
- **Fahrwerte** aus `carp.txt` (III, Brennender Asphalt): Drehmomentkurve, Gänge, Schaltzeit, Bremsen, Antriebsachse,
  Gewichtsverteilung, Abtrieb, Wendekreis, Lenk- und Pedalrampen, Reifenhaftung. Gerechnet wird damit in eigenem Code; der
  Programmcode der Vorlagen wurde nicht gelesen. Es fährt sich deshalb ähnlich, aber nicht genau gleich. Wo die Einheit einer
  Zahl nicht feststeht (Haftung, Gewichtsverlagerung, Rampen), ist sie abgestimmt.
- Der erste Teil und alle ab Porsche (2000) haben andere Formate und werden nicht gelesen.

## Technik

- `src/game.c`, `world.c`, `career.c`: Fahren, Gegner, Regeln; Verkehr und Polizei; Road Book. Sie kennen die Konsole nicht
  und werden auf dem PC getestet.
- `src/render.c`: PowerVR2. Eine Strecke ist eine Reihe von Blöcken in 16-Bit-Zahlen mit eigenem Maßstab, die
  Matrixeinheit des SH4 rechnet sie direkt auf den Bildschirm. Texturen: VQ mit Mipmaps.
- Autos sind Dreiecksstreifen. Der Rückspiegel ist ein zweiter Durchgang mit wenigen Blöcken, den der PowerVR2 auf seine Kacheln beschneidet.
- Bei mehreren Spielern läuft das für jede Ansicht. Geschnitten wird nur alle 32 Zeilen, daher der Streifen in der Mitte. Sicht und Details sind kürzer;
  in Flycast sind es mit zwei bis vier Spielern 60 Bilder je Sekunde. Auf echter Hardware ist das nicht gemessen.
- Beim Laden werden die Ecken jedes Blocks sortiert, damit in der Ferne nur die der einfachen Form gerechnet werden. Auch die eigenen Autos haben eine
  einfache Form mit aufgemalten Rädern (`own.py`, `_afar`).
- `src/radio.c`, `lang.c`: wer was sagt, Wörter in zwei Sprachen; beide laufen auch auf dem PC. `film.c`: Filme.
- `src/main.c`: Menüs, Ton, Controller, Speicherkarte.
- `tools/rdata`: Konverter in Python, dazu die eigenen Strecken, Autos, Klänge und die Musik.
- `tools/rdata/drive.py`: Fahrwerte aus `carp.txt` und die der eigenen Autos.
- `src/data.h`: die Formate auf der Disc.

In Flycast läuft es mit 60 Bildern je Sekunde bei im Mittel 3 bis 9 ms Rechenzeit je Bild, auch mit einer importierten Strecke und
vollem Verkehr.
**Auf einer echten Dreamcast ist es noch nicht getestet**, dort kann es langsamer sein.

## Lizenz

GPL v3. Die Beschreibung der fremden Dateiformate stammt aus [LibOpenNFS](https://github.com/OpenNFS/LibOpenNFS)
(MIT-Lizenz), die der gepackten Klänge geht auf Valery V. Anisimovsky und Dmitry Kirnocenskij zurück, die der Sprache (MicroTalk) auf utkencode von Andrew D'Addesio (gemeinfrei). Die Buchstaben sind aus DejaVu Sans. „Need for Speed“ ist eine Marke von Electronic Arts.
