# Speed Dreams für Dreamcast

Eine Portierung des freien Rennsimulators **Speed Dreams 2.3.0** ([speed-dreams.net](https://www.speed-dreams.net)), einer
Weiterentwicklung von TORCS. Physik (Simu V4), Streckenmodell, Kollisionen und Computerfahrer (USR) sind die des Originals.
Grafik, Klang, Menü und geteilter Bildschirm sind die der [TORCS-Portierung](../torcs/README.md) in diesem Repository.

* **Rennen** gegen bis zu sieben Gegner in vier Stärken und **freies Training**
* **Meisterschaft** über mehrere Strecken mit Punkten, auf Wunsch mit Qualifikation
* **ein bis vier Spieler** an einem Bildschirm, mit bis zu acht Autos auf der Strecke
* neun Sportwagen mit bis zu sechs Lackierungen; Automatik oder Schaltung von Hand, Fahrhilfen abschaltbar
* 14 Strecken: Alicante, Allondaz, Auriac, Charmey, Chemisay, Corkscrew, Espie, Forza, Hidden Valley, Karwada,
  Melbourne und die Ovale Arizona, Manton und Mile
* mehrere Kameras, Einstellungen und Rundenrekorde auf der Speicherkarte, Deutsch oder Englisch

## Steuerung

| | |
| --- | --- |
| Gas | R oder A |
| Bremse, im Stand rückwärts | L oder B |
| Lenken | Stick oder Steuerkreuz |
| Gang hoch / runter (von Hand) | Steuerkreuz oben / unten |
| Tempo für die Boxengasse (bei Automatik) | Steuerkreuz unten halten |
| Nach hinten sehen | X |
| Kamera | Y |
| Pause | Start |

Die Liste steht auch im Spiel, im Hauptmenü und in der Pause unter „Steuerung“; dort stellt jeder mit links/rechts an seinem Controller
ein, wie stark er lenkt (1 bis 9, normal ist 5). Alle Menüs gehen mit Steuerkreuz oder Stick, A oder Start und B, gleich in welchem
Anschluss der Controller steckt. Wird er im Rennen abgezogen, hält es an; in einem anderen freien Anschluss geht es damit weiter.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Speed Dreams“: Er lädt die beiden
Quelltext-Archive (950 MB) von SourceForge und wandelt sie um. Selbst übersetzen, mit KallistiOS:

```sh
python3 speeddreams/tools/make_data.py DATEN speed-dreams-src-base speed-dreams-src-hq-cars-and-tracks   # die ausgepackten Archive
make -C speeddreams DATA=/ordner/DATEN          # build/speeddreams/speeddreams.cdi und gdi/
```

Im Grundpaket (`base`) liegt nur die Strecke Espie, die anderen 13 stehen in `hq-cars-and-tracks`. Dessen Strecke
Brondehach fehlt hier: Sie stammt aus einem kommerziellen Spiel und hat keine klare Lizenz.

## Tests

```sh
make -C speeddreams -f Makefile.host            # die Rennen ohne Bild auf dem PC
bash speeddreams/tests/tracks.sh RACE ORDNER    # auf jeder Strecke eine Runde mit sechs Autos
make -C speeddreams TOUR=1 DATA=...             # Disc, die alle Strecken abfährt; 2: mehrere Spieler, 3: Menüs, 4: Rennende
make -C speeddreams bench DATA=...              # Disc, die nur die Rechenzeit misst
```

## Stand

Getestet nur in Flycast, **nicht auf einer echten Konsole**. Auf allen 14 Strecken kommen sechs Computerfahrer ins Ziel. Mit
acht Autos auf der Strecke läuft es dort allein meist mit 47 bis 60 Bildern je Sekunde, zu zweit mit 37 bis 49, zu viert mit
29 bis 39 und im Gedränge am Start mit etwa 25. Das Laden einer Strecke dauert dort 2 bis
4 Sekunden, von einer CD länger.

* Die Physik rechnet wie das Original in Schritten von 2 ms, bei vielen Autos von bis zu 4 ms. Die Rundenzeiten der
  Computerfahrer ändern sich dadurch um weniger als ein Prozent.
* Gerechnet wird mit einfacher statt doppelter Genauigkeit; der Prozessor kann nur die in Hardware.
* Es fehlen: Karriere und Meisterschaften, Wetter und Tageszeiten, die übrigen Wagenklassen und Computerfahrer, das Netzwerkspiel.

## Aufbau

| | |
| --- | --- |
| `../engine/speeddreams/` | Quelltext von Speed Dreams, mit „Dreamcast:“ gekennzeichneten Änderungen |
| `sys/` | der Rennablauf, die Fahrer an den Controllern, Anschluss an den Rahmen der TORCS-Portierung |
| `../torcs/sys/` | Grafik, Klang, Menü; `tools/names.py` setzt den Namen des Spiels ein |
| `tools/sddata/` | macht aus den Archiven die Dateien für die Disc, mit den Wandlern in `../torcs/tools/tdata`; `forms.bin` ersetzt dabei den Compiler, den diese brauchen (neu machen mit `forms.py`, wenn sie sich ändern) |
| `compat/` | Header für den Compiler der Konsole |

## Lizenz

Speed Dreams: GPL, Version 2 oder später; Strecken, Autos, Bilder und Klänge Freie Kunst Lizenz, GPL oder CC-BY (die
Urheber stehen auf der Disc in `CREDITS.TXT`); SOLID 2.0: LGPL. Die
Dateien in diesem Ordner: © 2026 Pascal Papara, GPL v3. Siehe [LICENCE.TXT](LICENCE.TXT).
