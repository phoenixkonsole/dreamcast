# Konverter für die PC-Version von Sonic Heroes

Liest Level, Himmel, Gegenstände mit ihrem Platz, Figuren mit ihren Bewegungen, Bilder, Kollision, Musik und Töne aus deiner eigenen PC-Version (Demo oder Vollversion) und schreibt sie in Formaten, die zur
Dreamcast passen: Dreiecke in Reihen, Ecken mit 16 Bit, Bilder mit VQ und kleineren Kopien, Ton als ADPCM.

**Das ist ein Konverter mit einem Viewer, kein vollständiger Port.** Im Viewer kann man durch ein Level fliegen oder mit Sonic, Tails und Knuckles hindurchlaufen:
Ringe sammeln, Kisten und Käfige öffnen, Gegner treffen und getroffen werden, mit Punkten, Leben, Kontrollpunkten, Teamangriff und Tönen. Das ist eigener Code
nach den Werten des Originals. Menüs, Schienen, Zwischenfilme und Bossgegner gibt es nicht.

```sh
python sonicheroes/tools/convert.py /ordner/heroes_trial.exe ZIEL            # die Demo, so wie sie heruntergeladen wurde
python sonicheroes/tools/convert.py "/ordner/SONICHEROES" ZIEL --levels s01  # ein installiertes Spiel, nur ein Level
python -m pytest sonicheroes/tests                                           # mit HEROES=/ordner/heroes_trial.exe auch gegen die Demo
```

Gebraucht werden Python, numpy und Pillow. Aus dem Spiel wird nichts gestartet. Wo Gegenstände stehen, wie sie sich drehen und was leuchtet, steht zum
Teil nur im Programm der Demo; dafür wurde es zerlegt und gelesen, aber nie ausgeführt und nicht übernommen. Drei Tabellen (die Farben des Regenbogens,
das Tempo der Figuren, die Wege durch die Loopings) liest der Konverter aus dem Programm deiner eigenen Version; findet er sie nicht, nimmt er eigene, gerundete Werte und sagt es. In diesem Repository liegen keine Daten
des Spiels. Die Demo (`heroes_trial.zip`, 139 MB, mit dem Level `s01`) gibt es bei
[archive.org](https://archive.org/details/heroes_trial).

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Lies die Lizenz deiner Version: Sie kann Bearbeiten und Weitergeben verbieten.
Dieses Projekt gehört nicht zu Sega.

## Ansehen auf der Dreamcast

`viewer/` zeigt, was der Konverter geschrieben hat: Es fliegt frei durch ein Level, lässt das Team hindurchlaufen (Y) und dreht einzelne Modelle.

```sh
source $KOS_BASE/environ.sh
make -C sonicheroes/viewer DATA=/voller/pfad/zu/ZIEL              # build/sonicheroes/viewer.cdi und gdi/
sonicheroes/viewer/test.sh /voller/pfad/zu/ZIEL /ordner/bilder    # geht in Flycast von selbst durch alles und macht Bilder
sonicheroes/viewer/keys.sh /voller/pfad/zu/ZIEL /ordner/bilder "x s c Up:1"    # drückt Tasten und macht nach jeder ein Bild
```

| Eingabe | Level, fliegen | Level, laufen | Modelle |
|---|---|---|---|
| Y | laufen, von hier aus | fliegen | Hilfe |
| Stick | umsehen | laufen | drehen |
| L, R | runter, hoch | Kamera drehen | ferner, näher |
| A | nächster Ort; mit Steuerkreuz schneller | springen; in der Luft: Sonic greift an, Tails fliegt, Knuckles gleitet | – |
| B | Musik | wer vorn ist | Musik |
| X | Kollision zeigen, eine Farbe je Art | Wirbel, Donnerschuss oder Feuerschlag | – |
| Steuerkreuz links, rechts | fliegen | – | anderes Modell |
| Steuerkreuz hoch, runter | fliegen | Musik, Kollision | andere Bewegung |
| L und R zusammen | – | Teamangriff, wenn Team 100 erreicht | – |
| Start | nächste Datei | ebenso | ebenso |

`test.sh` spielt mit einer Datei `PLAY.TXT` auch vorgegebene Tasten ab, siehe `acted()` in `viewer.c`.

In Flycast mit 16 MB belegt das Level der Demo mit allen Gegenständen und dem Team 4,7 MB Speicher; 1,2 MB Grafikspeicher bleiben frei. Beim Laufen durch fünf
Stellen des Levels zeigt es dort 38 bis 53 Bilder in der Sekunde, mit vielen Gegnern und Explosionen auf einmal auch weniger; das Original läuft mit 60. Bei wenigen
Bildern bleibt das Spieltempo gleich, solange es mindestens 10 sind. Flycast bildet den Speicher der Konsole nicht genau nach: Eine echte wird eher langsamer sein.
Alle Tasten wurden in Flycast mit einem nachgebildeten Controller geprüft. **Auf einer echten Konsole lief es noch nicht.**

## Wie nah es am Original ist

Verglichen wurde mit einer Aufnahme der PC-Demo und mit den Dateien selbst.

- **Level:** Gegenstände, Gegner, Blumen und Palmen stehen an denselben Stellen. Ringe drehen sich, spiegeln und werfen Schatten wie dort.
- **Bewegung:** Meer, Wasserfälle, Fahnen, Wolken, Möwen, Orcas, Beschleuniger und alle Bewegungen von Sonic, Tails, Knuckles und den Gegnern sind da.
- **Gegner** stehen, bemerken dich, drehen sich, rennen los, suchen dich und kehren zurück, mit den Entfernungen und dem Tempo des Originals; einzelne erscheinen
  erst, wenn du kommst. Beim Fliegen gilt die Kamera als Spieler. Sie bleiben auf dem Boden und in ihrem Bereich. Die fliegenden Gegner dieses Levels schweben auch im
  Original an ihrem Platz.
- **Effekte:** Spritzer an den Wasserfällen, Funken am Zielring, der Lichtblitz erscheinender Gegner, die bunten Punkte am Hinweisring und das Pulsieren der
  Sterne auf den Federn folgen den Werten aus Dateien und Programm. Wo der Zufall mitspielt, sieht es jedes Mal etwas anders aus, wie im Original.
- **Zielring und Hinweisring:** Das Tempo ist aus dem Programm gelesen. Der Hinweisring dreht sich nicht, er wechselt nur die Farbe.
- **Schatten** werden vom Boden abgezogen wie im Original, auf hellem und dunklem Grund. Unter Gegnern liegt je einer unter dem Körper und unter beiden Füßen.
- **Schüsse:** Eine Kanone sammelt sich, die Kugel fliegt und zerplatzt mit Tempo, Größe und Dauer des Originals. Wer getroffen wird, verliert seine Ringe; sie
  springen umher und lassen sich wieder aufsammeln.
- **Treffer:** Gegner, Kisten, Käfige und Felsen gehen mit den Modellen, Flammen und Wolken des Spiels kaputt; was in einer Kiste war, erscheint und wirkt.
- **Team:** Laufen, Springen und Bremsen folgen den Werten des Originals, Federn, Beschleuniger und Ringe ihren Werten im Level. Wirbel, Donnerschuss, Feuerschlag,
  Kugel und Schutzschild haben die Modelle und Funken des Spiels.
- **Reichweite, Dauer und Takt** der Angriffe, die Schüsse der fliegenden Gegner, Schild und Schuhe, Federn, Sprungrampen und Kanonen folgen den Zahlen aus Programm
  und Level. Drei Federn nebeneinander werfen senkrecht hoch und geben einmal, was in ihnen steckt.
- **Kamera:** Sie steht, wo die Kameradatei des Levels sie haben will: 316 Bereiche mit eigenem Ort, Ziel und Abstand.
- **Loopings:** 15 Wege führen das Team hindurch, in beide Richtungen.
- **Punkte, Leben, Kontrollpunkte:** Ringe, Gegner und Kisten zählen wie im Original, 100 Ringe geben ein Leben. Nach einem Sturz geht es am letzten Kontrollpunkt
  weiter, ohne Leben beginnt das Level neu.
- **Musik:** zweikanalig, mit der Schleife des Originals. Zurückgewandelt liegt der Fehler 24 bis 28 dB unter der Musik, auch nach jedem Rücksprung.
- **Töne** haben die Abtastrate und die Kanäle des Originals. Sprünge, Angriffe, Treffer, Ringe, Federn und anderes haben im Viewer den Ton, den
  das Programm dafür nennt.

Bewusst oder noch anders:

- Nach Augenmaß eingestellt, nicht gelesen: wie weit der Teamangriff reicht und wie er aussieht, wie lange der Wirbel dauert, der Umkreis von Knuckles' Aufprall, das
  Mindesttempo im Looping, wie weich die Kamera von einem Bereich in den nächsten wechselt, das Funkeln beim Einsammeln und wie Käfige zerfallen.
- Stufen der Figuren werden an Kontrollpunkten gezählt, machen die Angriffe aber nicht stärker.
- Die großen Bonusringe und die Schienen wirken nicht. Die Figuren sprechen nicht.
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
| `sNN_cam.bin` | Bereiche der Kamera | ja, für das erste Team; neun Arten der Führung, die übrigen folgen dem Team |
| `se_*_tbl.bin` | welcher Ton wozu | die 31 Töne, die der Viewer braucht |
| `*.exe` | Programm des Spiels | nur die drei Tabellen; wird nie gestartet |
| `sNN_light.bin` | Licht | ja |
| `textures/eff_shadow.txd` | Schatten | ja |
| `cmn_ptcl.bin`, `sNN_ptcl.bin`, `textures/cmn_effect.txd`, `textures/ef_uv00.txd` | Funken und Spritzer | die Arten in `s01` und alle für Treffer |

Die Demo wird in etwa 20 bis 30 Sekunden zu 22 MB.

**Die Vollversion ist nicht getestet**, weil hier keine vorliegt. Geprüft ist ihr Aufbau: Die Daten der Demo als Ordner `dvdroot` mit dem Programm daneben ergeben
Byte für Byte dasselbe wie die Demo selbst, und auch ohne lesbares Programm läuft die Umwandlung durch. Level, Figuren, Musik und Töne sollten
sich lesen lassen, da die Formate dieselben sind. Gegenstände, die es nur in anderen Leveln gibt, nennt der Konverter als unbekannt und zeigt sie nicht.

Die Formate der Ausgabe stehen oben in `bank.py` (Modelle, Bilder), `motion.py` (Bewegungen), `objects.py` (was wo steht), `play.py` (das Team und was es braucht), `ways.py` (Kamera und Loopings), `sound.py` (Musik, Töne) und
`convert.py` (Rest), alle in `tools/shdata/`.
