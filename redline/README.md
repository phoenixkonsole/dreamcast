# Redline Atlas

Ein eigenes Rennspiel für die Dreamcast: drei Strecken, drei Autos, sechs Wagen am Start, dazu Tag, Dämmerung und Nacht.
Engine, Fahrphysik, Gegner, Menüs, Musik, Strecken und Autos stammen aus diesem Projekt.

Strecken und Autos der PC-Rennspiele **Need for Speed II, II SE, III und Brennender Asphalt** kannst du aus deiner Kopie
oder deren Demo mit auf die Disc nehmen. Der Konverter liest nur die Dateien, die du ihm gibst. Er lädt nichts herunter
und startet nichts. Redline Atlas ist kein Nachbau dieser Spiele und kein Produkt von Electronic Arts.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Redline Atlas“:

```sh
python tools/gdicreator/gdicreator.py --redline ZIEL                       # nur die eigenen Inhalte
python tools/gdicreator/gdicreator.py /ordner/mit/demo.zip --redline ZIEL  # dazu deine Strecken und Autos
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

Modi: **Race** (1 bis 9 Runden), **Knockout** (der Letzte jeder Runde scheidet aus), **Time Trial** (gegen die eigene
beste Runde als Geist). Jede Strecke geht auch rückwärts. Einstellungen und Bestzeiten kommen auf die Speicherkarte,
der Geist bleibt nur bis zum Streckenwechsel oder Ausschalten.

## Was der Import kann

| Dateien | Spiel | Stand |
|---|---|---|
| `.frd` mit `.col` und `.qfs`, `car.viv` | III | mit den Dateien einer Demo getestet |
| `.trk` mit `.col` und `.qfs`, `.geo` | II, II SE | nur mit selbst erzeugten Testdateien |
| `.frd` mit `.qfs`, `car.viv` | Brennender Asphalt | nur mit selbst erzeugten Testdateien |

- Übernommen werden Gelände, Texturen, Straßenverlauf, Modelle, Lackfarben, Masse und Höchstgeschwindigkeit.
- Nicht übernommen werden Himmelsbilder, Fahrbahnmarkierungen aus getrennten Bildern, bewegte Objekte (sie stehen still),
  Verkehr, Polizeijagden, Karriere, Musik, Klänge und die Fahrphysik.
- Der erste Teil und alle ab Porsche (2000) haben andere Formate und werden nicht gelesen.

## Technik

- `src/game.c`: Fahren, Gegner, Regeln. Kennt die Konsole nicht und wird auf dem PC getestet.
- `src/render.c`: PowerVR2. Eine Strecke ist eine Reihe von Blöcken in 16-Bit-Zahlen mit eigenem Maßstab, die
  Matrixeinheit des SH4 rechnet sie direkt auf den Bildschirm. Texturen: VQ mit Mipmaps.
- `src/main.c`: Menüs, Ton, Controller, Speicherkarte.
- `tools/rdata`: Konverter in Python, dazu die eigenen Strecken, Autos, Klänge und die Musik.
- `src/data.h`: die Formate auf der Disc.

In Flycast läuft es mit 60 Bildern je Sekunde bei 10 bis 12 ms Rechenzeit je Bild, auch mit einer importierten Strecke.
**Auf einer echten Dreamcast ist es noch nicht getestet**, dort kann es langsamer sein.

## Lizenz

GPL v3. Die Beschreibung der fremden Dateiformate stammt aus [LibOpenNFS](https://github.com/OpenNFS/LibOpenNFS)
(MIT-Lizenz). Die Buchstaben sind aus DejaVu Sans. „Need for Speed“ ist eine Marke von Electronic Arts.
