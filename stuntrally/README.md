# Stunt Rally für Dreamcast

Eine Portierung von **Stunt Rally 2.7** von CryHam und anderen ([stuntrally.tuxfamily.org](https://stuntrally.tuxfamily.org/)):
Rallye auf 18 Strecken mit Sprüngen, Loopings, Glasröhren und Ausflügen auf fremde Planeten. Die Fahrzeuge fahren mit der
Physik des Originals (VDrift, Reifen nach Pacejka, 120 Schritte in der Sekunde mit je acht Teilschritten); neu für die
Konsole sind Grafik, Kollision, Klang und Menü. Deutsch oder Englisch.

* **18 Strecken**, vorwärts und rückwärts, dazu **fünf Pokale**
* **13 Fahrzeuge**: Rallyewagen, Sportwagen, Geländewagen, Sechs- und Achtrad, Motorrad, Monstertruck, Schwebegleiter und eine Kugel
* **Geister**: die Rekordfahrten des Originals oder deine eigene beste Runde
* Lose Kisten und Fässer fliegen weg, Wasser und Schlamm bremsen, Schub nach vorn
* Fahrhilfen, Schub und Schaden einstellbar; Rekorde, Medaillen und Einstellungen auf der Speicherkarte

## Steuerung

| | |
| --- | --- |
| Gas | R oder A |
| Bremse, im Stand rückwärts | L |
| Lenken | Stick oder Steuerkreuz links, rechts |
| Handbremse | B |
| Schub | X |
| Blick wechseln | Y |
| Zurückschauen | Steuerkreuz runter |
| Zurück zur letzten Stelle, gleich noch einmal: eine weiter zurück | Steuerkreuz hoch |
| Pause | Start |

Liegt das Auto auf dem Dach, dreht der Stick es wieder um.

Die Belegung steht auch im Spiel, im Menü und in der Pause unter „Steuerung“. Wie das Auto lenkt, stellt „Lenkung“ in den
Einstellungen ein: Normal, Sanft (kleine Ausschläge wirken weniger, das Steuerkreuz lenkt langsam ein) oder Direkt. Es zählt jeder
angeschlossene Controller, gleich in welcher Buchse.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Stunt Rally“. Selbst übersetzen, mit KallistiOS:

```sh
pip install numpy pillow meshoptimizer
make -C stuntrally                   # build/stuntrally/stuntrally.cdi und gdi/; holt einmal 1,2 GB Quelldaten
make -C stuntrally test              # fährt auf dem PC, ohne KallistiOS
```

Der Umsetzer in `tools/srdata` rechnet Gelände, Straßen, Röhren, Pflanzen, Gebäude und Autos des Originals für die Konsole um.
Grafik, Menü und Klang liegen in [`racekit`](../racekit), das auch für andere Rennspiele gedacht ist; die Physik in `engine/stuntrally`.

## Was fehlt und was geprüft ist

* Nicht dabei: die übrigen Strecken und Autos, mehrere Spieler, Regen und Schnee, der Editor. Computergegner hat auch das Original
  nicht, dort wie hier fährt man gegen Geister.
* Die Aufnahmen der Rekordfahrten des Originals dienen als Prüfung: Auf allen Strecken mit Geist liegt unter ihrem Weg Boden, und
  nichts steht darin. Ein Testfahrer beginnt außerdem alle fünf Sekunden ihres Weges mit ihrem Tempo und bleibt fast überall auf
  der Bahn (mindestens 96 von 100 Stücken je Strecke). Sprünge und Loopings gehen also mit der Physik der Konsole auf.
* „Shore“ wurde im Original nach der Aufnahme umgebaut. Der Geist dort ist deshalb nicht der des Originals, sondern eine saubere
  Runde des Testfahrers; rückwärts gibt es keinen. Auch „Infinity“ hat wie im Original keinen.
* Ganze Rennen schafft der Testfahrer auf 13 Strecken in beide Richtungen, auf Infinity, Spring Rise und Shore vorwärts. Auf Mars
  und Green Star fährt er nur die Stücke. Infinity rückwärts ist nicht nachgewiesen.
* Anders als im Original: Wer kurz nach dem Zurücksetzen noch einmal zurücksetzt, kommt eine Stelle weiter zurück und hat mehr
  Anlauf (das Original kann dafür die Zeit zurückdrehen). Stellen, an denen das Auto kopfüber hing, zählen nicht.
* Der Ton wurde aus dem Emulator aufgenommen und mit den Dateien verglichen: Musik, Motor und Signale stimmen. Einstellungen und
  Rekorde wurden gespeichert und nach einem Neustart von der Speicherkarte geladen.
* Zahlen an krummen Adressen, bei denen nur die echte Konsole anhält und Flycast weiterläuft, sucht `make ALIGN=1 TOUR=...`
  (`racekit/rk_align.cpp`, in Flycast mit `Dreamcast.RamMod32MB=yes`). In Menüs, Speichern, Laden, einem ganzen Pokal, auf allen
  Strecken und mit sieben Fahrzeugen, auch Gleiter und Kugel, gab es keinen Fund.
* Getestet nur in Flycast: Menüs 60, Rennen etwa 35 bis 55 Bilder in der Sekunde. Braucht ein Bild zu lange, werden ferne Dinge gröber.
  Auf einer echten Konsole wurde das Spiel noch nicht gestartet, sie kann langsamer sein.

## Lizenz

GPL v3 oder später ([LICENSE](LICENSE)). Alle Urheber von Autos, Strecken, Pflanzen, Bildern, Tönen und Musik mit ihren Lizenzen
nennt `CREDITS.TXT` auf der Disc, erzeugt aus den Angaben des Originals.
