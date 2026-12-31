# Konverter für die PC-Version von Sonic Heroes

Liest Level, Himmel, Gegenstände mit ihrem Platz, Figuren mit ihren Bewegungen, Bilder, Kollision, Musik und Töne aus deiner eigenen PC-Version (Demo oder Vollversion) und schreibt sie in Formaten, die zur
Dreamcast passen: Dreiecke in Reihen, Ecken mit 16 Bit, Bilder mit VQ und kleineren Kopien, Ton als ADPCM.

**Das ist ein Konverter, kein Port.** Das Spiel selbst (Steuerung, Regeln, Ablauf) ist nicht dabei. Nachgebaut ist nur, was man beim Umsehen im Level sieht:
wie die Gegner umherlaufen und welche Funken und Spritzer dort entstehen.

```sh
python sonicheroes/tools/convert.py /ordner/heroes_trial.exe ZIEL            # die Demo, so wie sie heruntergeladen wurde
python sonicheroes/tools/convert.py "/ordner/SONICHEROES" ZIEL --levels s01  # ein installiertes Spiel, nur ein Level
python -m pytest sonicheroes/tests                                           # mit HEROES=/ordner/heroes_trial.exe auch gegen die Demo
```

Gebraucht werden Python, numpy und Pillow. Aus dem Spiel wird nichts gestartet. Wo Gegenstände stehen, wie sie sich drehen und was leuchtet, steht zum
Teil nur im Programm der Demo; dafür wurde es zerlegt und gelesen, aber nie ausgeführt und nicht übernommen. In diesem Repository liegen keine Daten
des Spiels. Die Demo (`heroes_trial.zip`, 139 MB, mit dem Level `s01`) gibt es bei
[archive.org](https://archive.org/details/heroes_trial).

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Lies die Lizenz deiner Version: Sie kann Bearbeiten und Weitergeben verbieten.
Dieses Projekt gehört nicht zu Sega.

## Ansehen auf der Dreamcast

`viewer/` zeigt, was der Konverter geschrieben hat: Es fliegt frei durch ein Level und dreht einzelne Modelle. Es ist kein Spiel.

```sh
source $KOS_BASE/environ.sh
make -C sonicheroes/viewer DATA=/voller/pfad/zu/ZIEL              # build/sonicheroes/viewer.cdi und gdi/
sonicheroes/viewer/test.sh /voller/pfad/zu/ZIEL /ordner/bilder    # geht in Flycast von selbst durch alles und macht Bilder
sonicheroes/viewer/keys.sh /voller/pfad/zu/ZIEL /ordner/bilder "x s c Up:1"    # drückt Tasten und macht nach jeder ein Bild
```

| Eingabe | Level | Modelle |
|---|---|---|
| Stick | umsehen | drehen |
| Steuerkreuz links, rechts | fliegen, mit A schneller | anderes Modell |
| Steuerkreuz hoch, runter | fliegen | andere Bewegung |
| L, R | runter, hoch | ferner, näher |
| A | nächster Ort | – |
| X | Kollision zeigen, eine Farbe je Art | – |
| Start, B, Y | nächste Datei, Musik, Hilfe | ebenso |

In Flycast mit 16 MB belegt das Level der Demo mit allen Gegenständen 3,5 MB Speicher; 1,4 MB Grafikspeicher bleiben frei. Es läuft dort mit 15 bis 35
Bildern in der Sekunde, einzelne Modelle mit 60. Der Emulator lief dabei ohne Grafikkarte; wie schnell eine Konsole ist, sagt das nicht. Alle Tasten wurden
in Flycast mit einem nachgebildeten Controller geprüft. **Auf einer echten Konsole lief es noch nicht.**

## Wie nah es am Original ist

Verglichen wurde mit einer Aufnahme der PC-Demo und mit den Dateien selbst.

- **Level:** Gegenstände, Gegner, Blumen und Palmen stehen an denselben Stellen. Ringe drehen sich, spiegeln und werfen Schatten wie dort.
- **Bewegung:** Meer, Wasserfälle, Fahnen, Wolken, Möwen, Orcas, Beschleuniger und alle Bewegungen von Sonic, Tails, Knuckles und den Gegnern sind da.
- **Gegner** stehen, bemerken dich, drehen sich, rennen los, suchen dich und kehren zurück, mit den Entfernungen und dem Tempo des Originals; einzelne erscheinen
  erst, wenn du kommst. Die Kamera gilt dabei als Spieler. Sie bleiben auf dem Boden und in ihrem Bereich. Die fliegenden Gegner dieses Levels schweben auch im
  Original an ihrem Platz.
- **Effekte:** Spritzer an den Wasserfällen, Funken am Zielring, der Lichtblitz erscheinender Gegner, die bunten Punkte am Hinweisring und das Pulsieren der
  Sterne auf den Federn folgen den Werten aus Dateien und Programm. Wo der Zufall mitspielt, sieht es jedes Mal etwas anders aus, wie im Original.
- **Zielring und Hinweisring:** Das Tempo ist aus dem Programm gelesen. Der Hinweisring dreht sich nicht, er wechselt nur die Farbe.
- **Schatten** sind auf jeden Boden abgestimmt, sodass sie dort im Mittel so dunkel sind wie im Original.
- **Musik:** zweikanalig, mit der Schleife des Originals. Zurückgewandelt liegt der Fehler 24 bis 28 dB unter der Musik, auch nach jedem Rücksprung.
- **Töne** haben die Abtastrate und die Kanäle des Originals. Der Viewer spielt nur Musik ab, die Töne wurden zurückgewandelt und verglichen.

Bewusst oder noch anders:

- Treffer gibt es nicht: Gegner schießen und verschwinden nicht, Kisten gehen nicht auf, Ringe bleiben. Damit fehlen auch die Effekte dazu und alle, die von
  Sonic und den anderen selbst ausgehen.
- Der Regenbogen am Hinweisring ist mit einer eigenen, ähnlichen Farbfolge nachgebildet.
- Schatten: Die Konsole kann nur malnehmen, das Original zieht ab. Innerhalb eines Schattens mit hellen und dunklen Stellen bleibt daher ein kleiner Unterschied.
  Die kleinen Schatten unter den Füßen der Gegner fehlen.
- Bilder haben die Größe des Originals, höchstens 256 Punkte (vier der 84 Bilder im Level haben im Original 512); Farben und Ecken sind gerundet. `--limit 128` spart Speicher.
- Die Musik springt bis zu 2 Sekunden später zurück als im Original, an einer leisen Stelle; zu hören ist dieselbe Folge.

## Was gelesen wird

| Datei | Inhalt | Stand |
|---|---|---|
| `heroes_trial.exe`, `dvdroot.dat`, `bgm.dat` | Behälter der Demo | vollständig |
| `.one`, `PRS` | gepackte Archive | vollständig |
| `sNN.one`, `textures/sNN.txd` | Level und Bilder | Formen, Farben, Bilder, Himmel |
| `sNN.txc`, `*.uvb` | Bilder, die wechseln oder wandern | ja |
| `sNN_blk.bin` | welche Teile man von wo sieht | ja |
| `collisions/*.cl` | Flächen mit Art und Richtung | Flächen ja, der Suchbaum dazu nicht |
| `*_dff.one`, `comobj.one`, `en_*.one`, `sNNobj.one` | Figuren, Gegner, Gegenstände | mit Knochen, Formen und Spiegelung |
| `bgm/*.adx`, `sound/*.pac` | Musik, Töne | ja; was zwei Merker je Ton bedeuten, ist nicht bekannt |
| `*_anm.one`, `*.anm`, `*.dma` | Bewegungen | ja |
| `sNN_db.bin`, `_pb`, `_p1` | was wo im Level steht | Platz und Werte ja; gezeigt werden die Arten aus `s01` |
| `sNN_light.bin` | Licht | ja |
| `textures/eff_shadow.txd` | Schatten | ja |
| `cmn_ptcl.bin`, `sNN_ptcl.bin`, `textures/cmn_effect.txd`, `textures/ef_uv00.txd` | Funken und Spritzer | die Arten, die in `s01` von selbst entstehen |

Die Demo wird in etwa 20 bis 30 Sekunden zu 21 MB.

**Die Vollversion ist nicht getestet**, weil hier keine vorliegt; nur ihr Aufbau als Ordner `dvdroot` ist vorgesehen. Level, Figuren, Musik und Töne sollten
sich lesen lassen, da die Formate dieselben sind. Gegenstände, die es nur in anderen Leveln gibt, nennt der Konverter als unbekannt und zeigt sie nicht.

Die Formate der Ausgabe stehen oben in `bank.py` (Modelle, Bilder), `motion.py` (Bewegungen), `objects.py` (was wo steht), `sound.py` (Musik, Töne) und
`convert.py` (Rest), alle in `tools/shdata/`.
