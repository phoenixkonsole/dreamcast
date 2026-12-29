# Sodium Nights

Ein eigenes Straßenrennspiel für die Dreamcast: nachts durch die Stadt, nasser Asphalt, Neon, Lachgas und eine Garage voller Teile.
Rundkurs, Knockout, Zeitfahren, Drift und Drag, zwölf Nächte Karriere, zwei Spieler auf einem Bildschirm, auf Deutsch oder Englisch.
Engine, Fahrphysik, Gegner, Regeln, Menüs und Musik stammen aus diesem Projekt, ebenso eine Stadt mit zwei Strecken, drei Autos und acht Felgen.

Hast du die PC-Demo von **Need for Speed Underground**, übernimmt der Importer daraus Stadt, Autos, Anbauteile, Folien, Felgen, Verkehr,
Fahrwerte, Klänge und Musik auf deine Disc. Gestartet wird daraus nichts, und der Programmcode des Spiels wurde nicht gelesen.
Sodium Nights ist kein Nachbau dieses Spiels und kein Produkt von Electronic Arts.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Sodium Nights“:

```sh
python tools/gdicreator/gdicreator.py --sodium ZIEL                     # nur die eigenen Inhalte
python tools/gdicreator/gdicreator.py /ordner/mit/demo --sodium ZIEL    # dazu deine Demo
```

Der Ordner darf die entpackte Demo enthalten, die `.exe`, wie sie verteilt wurde, eine ZIP oder deren Teile `.001`, `.002` und so weiter.
**Discs mit fremden Spieldaten sind nur für dich**, gib sie nicht weiter. Der Creator lädt für dieses Spiel nichts herunter.

Selbst übersetzen, mit KallistiOS:

```sh
make -C sodium                               # build/sodium/sodium.cdi und gdi/
make -C sodium GAMES="/ordner/mit/demo"      # mit deinen Dateien
make -C sodium test                          # Simulation auf dem PC
python -m pytest sodium/tests                # Importer; mit NFSU_DEMO=/ordner auch gegen die echte Demo
```

## Steuerung

| | |
|---|---|
| Stick, Steuerkreuz links und rechts | lenken |
| R | Gas |
| L | Bremse, rückwärts |
| A | Lachgas |
| B | Handbremse, zum Driften |
| X, Y | zurück- und hochschalten, wenn die Schaltung auf „von Hand“ steht |
| Steuerkreuz runter | zurückschauen |
| Steuerkreuz hoch | Kamera |
| Start | Pause |

In den Menüs: Steuerkreuz oder Stick, A wählt, B geht zurück. Die Tastenbelegung steht in den Optionen und im Pausenmenü, dazu die Lenkung des Sticks (normal, sanft, direkt).
Der Controller darf in jedem der vier Anschlüsse stecken; zu zweit spielen die ersten beiden angeschlossenen.

## Spielarten

| | |
|---|---|
| Rundkurs | Runden gegen bis zu drei Gegner, mit Verkehr |
| Knockout | der Letzte jeder Runde scheidet aus |
| Zeitfahren | allein gegen die Uhr |
| Drift | Punkte fürs Querfahren; lange Drifts ohne Berührung zählen mehr |
| Drag | geradeaus auf der offenen Strecke; ein guter Start und genaues Schalten entscheiden |

- **Schalten**: Der Bereich vor dem roten Feld bringt am meisten. Wer den Motor überdreht, verliert Tempo.
- **Lachgas** kommt aus einer Flasche, deren Größe vom Umbau abhängt. Stilpunkte füllen sie wieder.
- **Stil** gibt es für Drifts, knappes Vorbeifahren, Windschatten, Sprünge und saubere Abschnitte.
- **Nächte**: zwölf Rennen, die nacheinander aufgehen. Preisgeld kauft Autos und Umbauten.
- **Garage**: Lack, Folie, Anbauteile, Haube, Spoiler, Dach, Felgen, Neon, dazu sieben Umbauten für die Leistung.
- **Schilder, Hütchen, Absperrungen und Mülltonnen** fallen um, wenn ein Auto sie trifft, und bleiben bis zum nächsten Rennen liegen. Wo Platz ist, geht es über den Bordstein.
- **Zwei Spieler**: oben und unten auf einem Bildschirm, jeder mit eigenem Controller und Auto, dazu zwei Gegner.

- **Ansagen** und **Unschärfe** stehen in den Optionen. „leicht“ kostet keine Bilder je Sekunde, „voll“ zeichnet das Bild bei hohem Tempo und mit Lachgas doppelt und wird dabei langsamer; zu zweit gilt immer „leicht“.

Geld, Garage, Bestzeiten und Einstellungen kommen auf die Speicherkarte.

## Was der Import kann

| Dateien der Demo | Inhalt | Stand |
|---|---|---|
| `Tracks/STREAML1R?.BUN`, `STREAML1R?_nnnn.BUN`, `TRACKBnnnn.lzc`, `TEXnnnnTRACK.BIN` | Stadt, Straßen, Rennlinien, Laternen, Himmel | getestet |
| `Cars/*/GEOMETRY.BIN`, `TEXTURES.BIN`, `VINYLS.BIN` | Autos mit Anbauteilen und Folien, Verkehr | getestet |
| `Cars/WHEELS` | Felgen | getestet |
| `Global/GlobalB` | Fahrwerte: Drehmoment, Gänge, Gewicht, Radstand | getestet |
| `Global/InGameB`, `Global/GlobalB` | Bilder für Rauch, Funken, Feuer, Staub, Blätter, Reifenspuren, Lampenschein und Lichtkegel | getestet |
| `Sound/*.abk`, `Sndstreams/*.ast` | Motor, 15 Turbos, Reifen, Driften, Fahrbahn, Lachgas, Aufprall, Stadtgeräusche, Musik | getestet, der Klang nur gemessen, nicht gehört |

Getestet heißt: mit einer Demo, im Emulator. Das Vollspiel hat andere Rennen und Autos im selben Format; das hat niemand geprüft.

- **Rekonstruiert** ist das Fahren aus den Fahrwerten und aus eigener Logik: Motor, Getriebe, Lachgas, Drift, Windschatten und Gegner
  rechnen in eigenem Code. Es fährt sich also ähnlich, aber nicht genau gleich.
- Aus den Shadern des PC wurde Eigenes: nasse Straße als zweite, spiegelnde Schicht, Lichtstreifen unter Lampen und Leuchtschrift,
  Umgebungsspiegelung im Lack.
- Texturen werden verkleinert (meist bis 128 Punkte), Modelle nach Entfernung vereinfacht, damit alles in 16 MB passt.
- Die **Unschärfe** ist ein eigenes Verfahren, die Filter der Demo wurden nicht gelesen.
- **Ansagen** hat die Demo nicht: In ihr stehen nur Verzeichnisse dafür, keine Aufnahmen. Die Stimme im Spiel stammt aus `tools/voice.py`,
  gesprochen von SVOX Pico (Apache-Lizenz 2.0), auf Deutsch und Englisch.
- **Nicht übernommen** werden Filme, Menüs, Schrift und Texte, die Figuren und der Aufbau der Karriere.

## Stand

Läuft im Emulator Flycast mit rund 60 Bildern je Sekunde, zu zweit mit etwa 45. Auf einer echten Dreamcast hat es noch niemand probiert.

## Aufbau

| | |
|---|---|
| `src/game.c` | Regeln, Fahrphysik, Gegner, Verkehr; läuft auch auf dem PC |
| `src/render.c` | Stadt, Autos, Licht, nasse Straße, Anzeigen |
| `src/main.c` | Menüs, Garage, Karriere, Klang, Speicherkarte |
| `src/lang.c` | Deutsch |
| `src/data.h` | die Dateien auf der Disc |
| `tools/sdata` | Importer (`source`, `bundle`, `city`, `cars`, `sound`), Vereinfachen und Packen (`town`, `pack`, `pictures`), Effektbilder (`fx`), eigene Inhalte (`own`) |

GPL v3. Schrift: DejaVu Sans.
