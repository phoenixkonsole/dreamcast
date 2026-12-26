# Redline Atlas

Ein eigenes Rennspiel für die Dreamcast: drei Strecken, drei Autos, sechs Wagen am Start, dazu Tag, Dämmerung und Nacht.
Dazu Verkehr, Polizei und ein Road Book mit 24 Prüfungen, Preisgeld und Garage. Engine, Fahrphysik, Gegner, Regeln, Menüs,
Musik, Strecken und Autos stammen aus diesem Projekt.

Strecken, Himmel, Autos, Klänge und Musik der PC-Rennspiele **Need for Speed II, II SE, III und Brennender Asphalt** kannst du
aus deiner Kopie oder deren Demo mit auf die Disc nehmen. Der Konverter liest nur die Dateien, die du ihm gibst. Er lädt nichts herunter
und startet nichts. Redline Atlas ist kein Nachbau dieser Spiele und kein Produkt von Electronic Arts.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Redline Atlas“:

```sh
python tools/gdicreator/gdicreator.py --redline ZIEL                       # nur die eigenen Inhalte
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
| Y | Kamera |
| Start | Pause |

## Modi

| | |
|---|---|
| Race | 1 bis 9 Runden gegen fünf Gegner |
| Knockout | der Letzte jeder Runde scheidet aus |
| Time Trial | gegen die eigene beste Runde als Geist |
| Getaway | allein vor der Polizei: Tempo, knappes Überholen und Entkommen geben Punkte |
| Patrol | du bist die Polizei und hältst vier Raser auf, bevor die Zeit um ist |

- **Verkehr** (keiner, wenig, viel) fährt in beiden Richtungen und bleibt nach einem Unfall kurz stehen.
- **Polizei**: Wer zu schnell an einer Streife vorbeifährt, wird verfolgt. Je länger die Jagd, desto mehr Wagen und
  Straßensperren. Wer eingeholt steht, ist gefasst. Im Rennen gibt es Strafzettel, beim dritten ist Schluss. Wer lange genug außer Sicht ist,
  ist entkommen.
- **Road Book**: 24 Prüfungen in sechs Kapiteln. Medaillen öffnen das nächste Kapitel, Preisgeld kauft Autos und
  Verbesserungen für Motor, Reifen und Getriebe. Das erste Auto ist frei. Importierte Strecken und Autos kommen mit vor.
- **Musik**: automatisch je nach Modus oder ein festes Stück, importierte Stücke wechseln sich ab.

Jede Strecke geht auch rückwärts. Einstellungen, Bestzeiten und das Road Book kommen auf die Speicherkarte, der Geist bleibt
nur bis zum Streckenwechsel oder Ausschalten.

## Was der Import kann

| Dateien | Spiel | Stand |
|---|---|---|
| `.frd` mit `.col` und `.qfs`, `car.viv` | III | mit den Dateien einer Demo getestet |
| `.trk` mit `.col` und `.qfs`, `.geo` | II, II SE | nur mit selbst erzeugten Testdateien |
| `.frd` mit `.qfs`, `car.viv` | Brennender Asphalt | nur mit selbst erzeugten Testdateien |

| `.hrz`, `sky.fsh`, `sfx.fsh`: Horizont, Wolken, Fahrbahnmarkierungen | III | mit den Dateien einer Demo getestet |
| `.hrz` oder `sky.qfs` mit `tr0.ini` | II, Brennender Asphalt | nur mit selbst erzeugten Testdateien |
| `.bnk`: Motor, Sirene, Reifen, Aufprall, Umgebung, Countdown | III | mit den Dateien einer Demo getestet |
| `.mus` mit `.map` oder `.lin`, `.asf`: Musik | alle | nur mit selbst erzeugten Testdateien |

- Übernommen werden Gelände, Texturen, Markierungen, Himmel, Straßenverlauf, Modelle, Lackfarben, Masse, Höchstgeschwindigkeit,
  Klänge und Musik (je Stück bis 110 Sekunden). Autos aus den Ordnern für Verkehr und Polizei fahren auch hier in diesen Rollen.
- Verkehr, Polizei und Road Book sind eigene Modi mit eigenen Regeln, nicht die der Vorlagen.
- Nicht übernommen werden Karriere, Menüs, Sprache, Filme, bewegte Objekte (sie stehen still) und die Fahrphysik.
- Der erste Teil und alle ab Porsche (2000) haben andere Formate und werden nicht gelesen.

## Technik

- `src/game.c`, `world.c`, `career.c`: Fahren, Gegner, Regeln; Verkehr und Polizei; Road Book. Sie kennen die Konsole nicht
  und werden auf dem PC getestet.
- `src/render.c`: PowerVR2. Eine Strecke ist eine Reihe von Blöcken in 16-Bit-Zahlen mit eigenem Maßstab, die
  Matrixeinheit des SH4 rechnet sie direkt auf den Bildschirm. Texturen: VQ mit Mipmaps.
- `src/main.c`: Menüs, Ton, Controller, Speicherkarte.
- `tools/rdata`: Konverter in Python, dazu die eigenen Strecken, Autos, Klänge und die Musik.
- `src/data.h`: die Formate auf der Disc.

In Flycast läuft es mit 60 Bildern je Sekunde bei 8 bis 14 ms Rechenzeit je Bild, auch mit einer importierten Strecke und
vollem Verkehr.
**Auf einer echten Dreamcast ist es noch nicht getestet**, dort kann es langsamer sein.

## Lizenz

GPL v3. Die Beschreibung der fremden Dateiformate stammt aus [LibOpenNFS](https://github.com/OpenNFS/LibOpenNFS)
(MIT-Lizenz), die der gepackten Klänge geht auf Valery V. Anisimovsky und Dmitry Kirnocenskij zurück. Die Buchstaben sind aus DejaVu Sans. „Need for Speed“ ist eine Marke von Electronic Arts.
