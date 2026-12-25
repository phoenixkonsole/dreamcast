# SPALTZEIT

Ein eigenes Dreamcast-Spiel, getrennt vom Doom-3-Port: 1968 stürzt ein
Hubschrauber über Vietnam durch einen Spalt in der Luft. Die Überlebenden
wachen in einer Bucht auf, in der noch Dinosaurier leben, und suchen einen Weg
nach Hause.

Geschichte, Figuren, Karte, Modelle, Texturen und Töne sind eigene Arbeit und
entstehen aus `tools/make_assets.py`. Einzige fremde Vorlage ist die Schrift
DejaVu Sans (freie Lizenz). Es steckt kein Code aus der Doom-3-Engine darin.

## Kapitel 1: Die Bucht

1. Am Wrack aufwachen, das Gewehr holen
2. Dem Pfad zum roten Rauch folgen, wo Funker Ruiz liegt
3. Ruiz gegen ein Rudel gefiederter Räuber verteidigen
4. Das Funkgerät auf die Anhöhe bringen und die Stellung halten
5. Am großen Räuber vorbei zum Spalt in der Schlucht. Er hört Schüsse und
   Laufen; geduckt im Farn findet er dich nur aus nächster Nähe

Nach dem Tod geht es am Anfang des Abschnitts weiter.

## Steuerung

| Taste | Wirkung |
|---|---|
| Stick | Umsehen |
| Y / A / X / B | vor / zurück / links / rechts |
| R / L | schießen / zielen |
| Steuerkreuz unten | ducken und aufstehen |
| Steuerkreuz oben | springen |
| Steuerkreuz links | laufen an und aus |
| Steuerkreuz rechts | nachladen |
| Start | weiter, Pause |

## Bauen

```sh
scripts/setup-toolchain.sh                # einmal, aus dem Hauptordner
source ~/kallistios/environ.sh
make -C spaltzeit                         # build/spaltzeit/spaltzeit.elf
spaltzeit/scripts/make-disc.sh            # build/spaltzeit/disc/disc.gdi
make -C spaltzeit test                    # spielt das Kapitel auf dem PC durch
make -C spaltzeit tour && spaltzeit/scripts/shots.py build/spaltzeit/tour.elf bilder/
```

Flycast startet das GDI oder die ELF-Datei direkt.

## Aufbau

| Datei | Inhalt |
|---|---|
| `tools/make_assets.py` | Insel (480 × 480 m), Pflanzen, eingerechnetes Licht, Texturen, Modelle, Töne |
| `src/story.h` | Orte, Ziele und alle Texte |
| `src/world.*` | Höhenfeld, Hindernisse, Deckung |
| `src/game.*` | Spieler, Waffe, Dinosaurier, Handlung; läuft auch auf dem PC |
| `src/creature.cpp` | Figuren, jedes Bild aus Ringen neu gestellt, Beine mit inverser Kinematik |
| `src/render.cpp` | PVR: Gelände mit drei Detailstufen, Wasser, Pflanzen, Himmel, Anzeige |
| `src/main.cpp` | Start, Eingabe, Ton, Zeitmessung |

## Stand und Messung

Flycast (`shots.py` und `make pilot`): 60 Bilder pro Sekunde in allen
Ansichten und im ganzen Kapitel. Die CPU braucht je Bild im Mittel 8–16 ms,
am meisten bei Räubern aus der Nähe (Mittel 16,2 ms, Spitze knapp 20 ms), bei
höchstens rund 13.900 Eckpunkten. Frei bleiben 1,2 MB Texturspeicher. Flycast
bildet Cache, Speicherzugriffe und Füllrate nur ungefähr ab. Auf echter
Hardware ist noch nichts gemessen, dort ist mit weniger zu rechnen, auch weil
die Schatten eine weitere durchsichtige Schicht über den Boden legen.

Schatten gibt es auf zwei Wegen. Pflanzen, Felsen und das Wrack stehen in
einer Schattenkarte der ganzen Insel (`shadow_map` in `make_assets.py`,
1024 x 1024 mit 16 Stufen). Figuren melden ihre Glieder über `gfx::cast`,
daraus entsteht jedes zweite Bild ein Umriss mit 32 oder 64 Texeln, der auf
das Gelände gelegt wird. Pflanzen werden ab `Kind::near` in `render.cpp` zu
Bildern, die zur Kamera zeigen.

Verdecktes wird weggelassen (`horizon` in `render.cpp`): Je Bildstreifen von
16 Punkten und Tiefenstufe von 4 m steht dort die Zeile, unter der Berge,
Felsen und Büsche alles verdecken. Als dicht zählt beim Strauch nur der Kern,
60 % der Breite und 68 % der Höhe, denn dort ist sein Bild zu rund 95 %
deckend. Das spart bis zu 27 % der Eckpunkte und bis zu 1,6 ms. In offenen
Ansichten kostet die Prüfung bis zu 0,4 ms. Ob nichts Sichtbares fehlt, zeigt
der Vergleich mit einer Fassung ohne Verdeckung, der überall 0 melden muss:

```sh
make tour offen
python3 scripts/shots.py ../build/spaltzeit/tour.elf bilder
python3 scripts/shots.py ../build/spaltzeit/offen.elf bilder-offen
python3 scripts/compare.py bilder bilder-offen unterschiede
```

Figuren haben drei Stufen nach Entfernung (`near`, `detail` in
`creature.cpp`): Zwischenringe, Finger, Zahnreihen und gewölbte Augen gibt es
nur in der Nähe. Die Zahl „verworfen“ der Rundreise muss 0 sein, sonst ist
eine Eckpunktliste voll und Teile des Bildes fehlen.

Offen:

- Test auf einer echten Dreamcast, vor allem Füllrate bei Laub und Rauch
- Schwierigkeit: bisher nur vom Testspieler gespielt, der sehr genau zielt
- Ton ist erzeugt und eingebunden, aber noch von niemandem angehört
- Musik, Speichern auf der VMU, Tastatur und Maus
- Whitlock und Ruiz bleiben an ihrem Ort, sie kämpfen noch nicht mit
- Weitere Kapitel hinter dem Spalt
