# Racer für Dreamcast

Eine Portierung des Fahrsimulators **Racer** von Ruud van Gaal ([racer.nl](http://www.racer.nl), Version 0.5.0). Die Autos fahren
mit der Physik des Originals: Reifen nach Pacejka, Federn, Differenzial, Kupplung, Motor mit Drehmomentkurve und
die Starrkörper-Bibliothek ODE, in Schritten von 5 ms.

Neu für die Konsole sind Grafik, Klang, Menü, Kameras, die Computergegner (Racer 0.5 hatte noch keine), der geteilte
Bildschirm und das Netzwerkspiel. Deutsch oder Englisch, je nach Einstellung der Konsole.

* **Rennen** gegen bis zu drei Gegner in vier Stärken, **Zeitfahren** und **zwei Spieler** auf geteiltem Bildschirm
* **Netzwerk:** zwei bis vier Konsolen in einem Rennen, dazu Computergegner; mit Breitband-, LAN-Adapter oder Modem
* Automatik oder Schaltung von Hand; vier Kameras, darunter der Platz am Steuer mit Zeigern im Armaturenbrett; nach dem Rennen die Fernsehkameras der Strecke
* **Wiederholung** nach dem Rennen (Y) oder aus der Pause: von der Strecke, von hinten oder vom Fahrersitz jedes Autos, mit
  Zeitlupe und Spulen. Sie bleibt nur bis zum Verlassen des Rennens erhalten
* Bremsspuren, Rauch, Staub, Spiegelungen auf dem Lack, Vibration
* Einstellungen und Rundenrekorde auf der Speicherkarte
* Dabei sind die Strecke Carlswood und der Renault Alpine A110. **Andere Autos und Strecken** nimmt der
  Umsetzer mit, wenn sie in `data/cars` und `data/tracks` des Racer-Ordners liegen, auch viele für neuere Versionen von Racer

## Steuerung

| | Automatik | von Hand |
| --- | --- | --- |
| Gas | R oder A | R |
| Bremse, im Stand rückwärts | L oder X | L |
| Gang hoch / runter | | A / X |
| Lenken | Stick oder Steuerkreuz links, rechts | ebenso |
| Handbremse | B | B |
| Kamera | Y | Y |
| Zurück auf die Strecke | Steuerkreuz unten | ebenso |
| Pause | Start | Start |

In den Menüs: Steuerkreuz oder Stick, A, B zurück, Start fährt los. Die Belegung steht auch im Spiel, im Menü und in der Pause unter „Steuerung“.
Die Controller dürfen in beliebigen Anschlüssen stecken: der erste ist Spieler 1, der nächste Spieler 2. Wird einer abgezogen, hält das Rennen an
(nicht im Netzwerk).

In der Wiederholung: A hält an, X Zeitlupe, L und R spulen (ganz gedrückt schneller), Y Kamera, hoch und runter anderes Auto, B zurück.

## Netzwerkspiel

Alle brauchen dieselbe Disc (dieselben Autos und Strecken). Modus „Netzwerk“ wählen, Strecke, Runden und zwei Autos einstellen, „Fahren“:

* **Einer lädt ein.** Es gelten seine Einstellungen; er startet das Rennen, wenn alle da sind
* **Die anderen** sehen ihn im selben Netz von selbst in der Liste. Sonst geben sie seine Adresse ein; er sieht sie unter den Mitspielern
* Jeder nimmt mit links und rechts eines der beiden Autos: Mehr als zwei Modelle passen nicht in den Speicher
* **Übers Internet** gilt die öffentliche Adresse des Gastgebers, und sein Router muss UDP-Port 24305 an die Konsole weiterleiten
* Das **Modem** wählt die Nummer, die der Browser der Konsole gespeichert hat, sonst eine beliebige mit dem Zugang „dream“/„dreamcast“,
  wie ihn ein DreamPi annimmt. Einladen sollte besser jemand mit Adapter
* Ein Netzwerkrennen hält nicht an. Steigt jemand aus, fährt der Computer weiter; geht der Gastgeber, ist das Rennen zu Ende

Jede Konsole rechnet ihr eigenes Auto und teilt 10- bis 25-mal in der Sekunde mit, wo es ist. Beim Rempeln können sich die Bilder kurz unterscheiden.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Racer“. Selbst übersetzen, mit KallistiOS:

```sh
make -C racer                        # build/racer/racer.cdi und gdi/; holt Quelltext und Daten von racer.nl
make -C racer DATA=/ordner/racer     # mit deinen Autos und Strecken
make -C racer ALIGN=1 TEST=60 MODE=0 ../build/racer-test0-align/racer.elf   # meldet Zugriffe, die nur die echte Konsole ablehnt
make -C racer test                   # Physik, Gegner und Umsetzer auf dem PC (braucht g++ -m32)
```

## Eigene Autos und Strecken

Ausprobiert mit 18 Autos und 12 Strecken aus dem Netz, für Racer 0.5 bis 0.9:

* Normale Straßen- und Rennwagen fahren so, wie es ihre Dateien vorgeben. Mit Fahrzeugen, die anders gebaut sind (Motorrad, Bus,
  Golfwagen), kommt die Physik von 0.5 oft nicht zurecht: Sie kippen um oder kommen kaum vom Fleck
* Neuere Autos und Strecken stellen Bilder in `car.shd` und `track.shd` ein. Davon werden Bild, Durchsicht und Glanz übernommen,
  aber keine Spiegelungen der Umgebung und keine Reliefs
* Zu große Bilder werden verkleinert, bis sie in den Speicher passen. Strecken mit mehr als etwa 100.000 Dreiecken lässt der Umsetzer
  aus und sagt es
* Gegner gibt es nur auf Rundkursen mit einer `spline.ini`, sonst bleibt das Zeitfahren

## Lizenz: nicht für kommerzielle Zwecke

Racer ist **keine freie Software im Sinn der GPL**. Der Autor erlaubt, Teile des Quelltexts in nicht kommerzieller Software zu
verwenden und die Dateien von racer.nl kostenlos weiterzugeben. Das Programm und Discs damit dürfen also **nicht verkauft
werden**. Der Quelltext von Racer liegt deshalb nicht in diesem Repository: `tools/fetch.py` lädt ihn von racer.nl und prüft
ihn. Die Dateien in diesem Ordner stehen unter der MIT-Lizenz und enthalten keinen GPL-Code aus den anderen Ordnern.
Alles Weitere steht in [LICENSE](LICENSE).

## Aufbau

| | |
| --- | --- |
| `src/sim.cpp`, `src/world.cpp` | führen die Autos von Racer; finden den Boden unter den Rädern und Hindernisse |
| `src/driver.c` | die Computerfahrer |
| `src/net.c`, `src/line.c` | Netzwerkspiel; Adapter und Modem |
| `src/replay.c` | zeichnet das Rennen auf und spielt es ab |
| `src/gfx.c`, `src/sound.c`, `src/main.c` | Grafik, Klang, Rennen und Menü |
| `compat/` | ersetzt Header von Racer, die OpenGL, Fenster, Netz und Klang des PCs brauchen |
| `tools/racerdata/` | macht aus einem Racer-Ordner die Dateien für die Disc |
| `tests/` | Tests mit einer erfundenen Strecke, ohne Download |

## Stand

Im Emulator Flycast getestet, dort meist mit 60 Bildern pro Sekunde und zu zweit mit 50 bis 60; auf
großen fremden Strecken sind es 30 bis 60. Auf einer echten Konsole wurde es noch nicht
ausprobiert, dort kann es langsamer laufen. Den Klang hat noch niemand mit den Ohren geprüft. Das Netzwerkspiel
lief zwischen zwei Emulatoren, auch mit Modem, 100 ms Verzögerung und 5 % verlorenen Paketen, und mit vier Teilnehmern im Test auf dem PC.
Im Emulator Flycast 2.7 kann der nachgebildete Breitbandadapter abstürzen; das betrifft auch andere Programme.
