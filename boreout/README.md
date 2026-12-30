# Boreout DC

Ein Arcade-Rennspiel für die Dreamcast: dichter Verkehr in beiden Richtungen, drei Gegner, und wer knapp vorbeifährt, im Gegenverkehr fährt oder
driftet, füllt den Boost. Wer trifft, sieht seinen Crash mehrmals aus wechselnden Kameras: Wagen verbeulen, Scheiben splittern, sie überschlagen sich und reißen andere mit.
Programm, Fahrmodell, Menüs und Missionen sind selbst geschrieben. Dabei sind eine eigene Küstenstraße (Cape Ledger), ein eigenes Auto
(Ledger GT), eigene Klänge und zwei eigene Lieder.

Hast du Burnout für den GameCube, kommen aus dem Image **deiner eigenen Disc** dazu: elf Strecken mit Himmel, Kulisse,
Texturen und Kollision, neun Autos und 15 Verkehrsfahrzeuge, Fahrwerte, Motorklänge, Effekte, Stimmen, dreizehn Lieder sowie Vorspann, Titel,
Menübilder, Karten, Schriften und Anzeigen. Gelesen werden nur Datendateien; Programmcode der Disc
wird weder gelesen noch gestartet. In diesem Repository liegen keine Daten daraus. Behalte so eine Disc für dich.
Boreout DC ist kein Nachbau und kein Produkt der Macher von Burnout.

## Disc machen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Boreout DC“:

```sh
python tools/gdicreator/gdicreator.py --boreout ZIEL --cdi                     # nur die eigenen Inhalte
python tools/gdicreator/gdicreator.py DEINE_DISC.rvz --boreout ZIEL --cdi      # dazu deine Disc: ISO, GCM, RVZ oder WIA
```

Für eine CD-R die `.cdi` nehmen, die `.gdi` ist für Emulatoren und Laufwerksersatz. Die Konsole muss MIL-CDs starten können.

## Steuerung

Rechter Trigger Gas, linker Trigger Bremse, A Boost, Y Kamera, Start Pause. In den Menüs A und B.

## Selbst bauen

```sh
source $KOS_BASE/environ.sh
make -C boreout                                 # build/boreout/boreout.cdi und gdi/
make -C boreout GAME="/pfad/deine disc.rvz"     # mit deiner Disc
make -C boreout test                            # ganze Rennen und alle Missionen auf dem PC
make -C boreout FLOW=1                          # Testfassung: bedient sich selbst und fährt Missionen im Zeitraffer
make -C boreout creator                         # Programm in den Image Creator legen
python -m pytest boreout/tests                  # Konverter; mit BOREOUT_IMAGE=/pfad auch gegen die echte Disc
```

## Stand

| | |
|---|---|
| Von der Disc | Strecken EU2, EU3, EU4, USA2, USA3, USA4 (außer EU4 auch rückwärts) mit Boden und Wänden (auch den unsichtbaren Sperren der Disc; wo weit und breit nichts steht, laufen wie im Original grüne Pfeile an ihnen entlang), Straßenlaternen, Bäume und Ampeln an ihren Plätzen, nachts mit Lichtschein, Himmel, Spiegelbilder für den Lack, Sonne im Himmelsbild, Dunstfarbe und Kulisse; Autos, Verkehr, Räder, Fahr- und Driftwerte, Motoren, Effekte, Stimmen, Musik; Vorspann, Titel, Menübilder, Karten, Schriften, Tacho, Boost-Anzeige, Schilder |
| Selbst gemacht | Programm, Ablauf der Menüs, Missionen, Fahrmodell, Crashs und Verformung, Kameras, Rauch, Flammen, Funken, Verhalten von Gegnern und Verkehr. Nach dem Augenschein des laufenden Originals, nicht nach seinem Programmcode |
| Einstellungen | wie auf dem Bildschirm des Originals: Steuerung (zwei Belegungen, Vibration), Lautstärke für Musik und Effekte, Stereo/Mono, Kamera, 4:3/16:9, Speichern/Laden, Musikspieler, Automatik oder Handschaltung; Lautstärke und Steuerung auch in der Pause |
| Geräusche | Motor, nächster Gegner, naher Verkehr (Motor und Fahrtwind, von seiner Seite, beim Kommen höher als beim Gehen), Luftstoß beim knappen Vorbeifahren, Hupen, Reifen, Fahrbahn, Wind, Kratzen, Stöße, Crashs (auch fremde), Glas, Bordstein, Schalten, Turbo, Herzschlag, Zeichen und Menü. Das Rauschen des Turbos ist unseres: die Disc hat keins |
| Fehlt noch | die langen Strecken EUM und USAM (zu groß für 16 MB), Meisterschaften, Zweispieler, Bewegungsunschärfe; Crash-Aufzeichnungen, Face Off, Survival, andere Sprachen; die Stimmen sind nur unter Special zu hören, weil noch nicht zugeordnet ist, was welche sagt |
| Getestet | mit einem Image (GBOP51) in Flycast. **Auf einer echten Konsole noch nicht.** |

Die Zuordnung einiger Klänge (Reifen, Rollen, Schalten) und die Abspielrate der Musik (32 kHz) sind aus den Daten errechnet, nicht nach Gehör geprüft.

## Sicherheit auf der Konsole

Jede Datei wird vor dem Benutzen geprüft, Lesefehler werden wiederholt, im Rennen ruht das Laufwerk (die Musik liegt im Speicher), die
Menge der Eckpunkte ist begrenzt, und die Sichtweite sinkt, wenn ein Bild zu lange braucht. Ohne Memory Card oder Controller läuft das Spiel weiter.
