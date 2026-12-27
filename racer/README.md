# Racer für Dreamcast

Eine Portierung des Fahrsimulators **Racer** von Ruud van Gaal ([racer.nl](http://www.racer.nl), Version 0.5.0). Die Autos fahren
mit der Physik des Originals: Reifen nach Pacejka, Federn, Differenzial, Kupplung, Motor mit Drehmomentkurve und
die Starrkörper-Bibliothek ODE, in Schritten von 5 ms.

Neu für die Konsole sind Grafik, Klang, Menü, Kameras, die Computergegner (Racer 0.5 hatte noch keine) und der geteilte
Bildschirm. Deutsch oder Englisch, je nach Einstellung der Konsole.

* **Rennen** gegen bis zu drei Gegner in vier Stärken, **Zeitfahren** und **zwei Spieler** auf geteiltem Bildschirm
* Automatik oder Schaltung von Hand; vier Kameras, darunter der Platz am Steuer; nach dem Rennen die Fernsehkameras der Strecke
* Bremsspuren, Rauch, Staub, Spiegelungen auf dem Lack, Vibration
* Einstellungen und Rundenrekorde auf der Speicherkarte
* Dabei sind die Strecke Carlswood und der Renault Alpine A110. **Andere Autos und Strecken für Racer 0.5** nimmt der
  Umsetzer mit, wenn sie in `data/cars` und `data/tracks` des Racer-Ordners liegen

## Steuerung

| | Automatik | von Hand |
| --- | --- | --- |
| Gas | R oder A | R |
| Bremse, im Stand rückwärts | L oder X | L |
| Gang hoch / runter | | A / X |
| Lenken | Stick oder Steuerkreuz | ebenso |
| Handbremse | B | B |
| Kamera | Y | Y |
| Zurück auf die Strecke | unten | unten |
| Pause | Start | Start |

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Racer“. Selbst übersetzen, mit KallistiOS:

```sh
make -C racer                        # build/racer/racer.cdi und gdi/; holt Quelltext und Daten von racer.nl
make -C racer DATA=/ordner/racer     # mit deinen Autos und Strecken
make -C racer test                   # Physik, Gegner und Umsetzer auf dem PC (braucht g++ -m32)
```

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
| `src/gfx.c`, `src/sound.c`, `src/main.c` | Grafik, Klang, Rennen und Menü |
| `compat/` | ersetzt Header von Racer, die OpenGL, Fenster, Netz und Klang des PCs brauchen |
| `tools/racerdata/` | macht aus einem Racer-Ordner die Dateien für die Disc |
| `tests/` | Tests mit einer erfundenen Strecke, ohne Download |

## Stand

Im Emulator Flycast getestet, dort meist mit 60 Bildern pro Sekunde und zu zweit mit 50 bis 60. Auf einer echten Konsole wurde es noch nicht
ausprobiert, dort kann es langsamer laufen. Den Klang hat noch niemand mit den Ohren geprüft. Es fehlen: Wiederholungen, Netzwerkspiel und die 3D-Zeiger am Armaturenbrett.
