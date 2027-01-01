# Konverter für die PC-Version von Sonic Heroes

Liest Level, Himmel, Gegenstände mit ihrem Platz, Figuren mit ihren Bewegungen, Bilder, Kollision, Musik und Töne aus deiner eigenen PC-Version (Demo oder Vollversion) und schreibt sie in Formaten, die zur
Dreamcast passen: Dreiecke in Reihen, Ecken mit 16 Bit, Bilder mit VQ und kleineren Kopien, Ton als ADPCM.

**Das ist ein Konverter mit einem Viewer, kein vollständiger Port.** Im Viewer kann man durch ein Level fliegen oder mit Sonic, Tails und Knuckles hindurchlaufen:
Titelbild, Levelname, Anzeige, Pause und Ergebnis, Ringe sammeln, Kisten und Käfige öffnen, Gegner treffen und getroffen werden, mit Punkten, Leben, Kontrollpunkten,
Teamangriff, Tönen und Stimmen. Das ist eigener Code nach den Werten des Originals. Zwischenfilme, Bossgegner und die Auswahl von Team und Level gibt es nicht.

```sh
python sonicheroes/tools/convert.py /ordner/heroes_trial.exe ZIEL            # die Demo, so wie sie heruntergeladen wurde
python sonicheroes/tools/convert.py "/ordner/SONICHEROES" ZIEL --levels s01  # ein installiertes Spiel, nur ein Level
python -m pytest sonicheroes/tests                                           # mit HEROES=/ordner/heroes_trial.exe auch gegen die Demo
```

Gebraucht werden Python, numpy und Pillow. Aus dem Spiel wird nichts gestartet. Wo Gegenstände stehen, wie sie sich drehen und was leuchtet, steht zum
Teil nur im Programm der Demo; dafür wurde es zerlegt und gelesen, aber nie ausgeführt und nicht übernommen. Vier Tabellen (die Farben des Regenbogens,
das Tempo der Figuren, die Wege durch Loopings und auf Schienen, welche Stimme wozu gehört) liest der Konverter aus dem Programm deiner eigenen Version; findet er sie nicht, nimmt er eigene, gerundete Werte oder lässt es weg und sagt es. In diesem Repository liegen keine Daten
des Spiels. Die Demo (`heroes_trial.zip`, 139 MB, mit dem Level `s01`) gibt es bei
[archive.org](https://archive.org/details/heroes_trial).

**Was herauskommt, enthält Daten von Sega und ist nur für dich.** Lies die Lizenz deiner Version: Sie kann Bearbeiten und Weitergeben verbieten.
Dieses Projekt gehört nicht zu Sega.

## Ansehen auf der Dreamcast

`viewer/` beginnt mit dem Titelbild: **Start** spielt das erste Level. In der Pause (Start) geht es weiter, von vorn los, zu den Einstellungen (freie Kamera, X und B tauschen) oder zurück
zum Titel. **B** im Titelbild zeigt stattdessen alles, was der Konverter geschrieben hat: frei durch ein Level fliegen, das Team hindurchlaufen lassen (Y), einzelne Modelle drehen.

| Beim Spielen | |
|---|---|
| Stick; L, R | laufen; Kamera drehen |
| A | springen; in der Luft: Sonic greift an, Tails fliegt, Knuckles gleitet; auf einer Schiene: abspringen |
| X | Wirbel, Donnerschuss oder Feuerschlag; auf einer Schiene: ducken und schneller werden |
| Y, B | wer vorn ist, wie es die Zeichen oben rechts zeigen |
| L und R zusammen | Teamangriff, wenn die Leiste voll ist |
| Start | Pause |

Beim Ansehen der Dateien:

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

In Flycast mit 16 MB belegt das Level der Demo mit allen Gegenständen und dem Team 5,5 MB Speicher; 0,7 MB Grafikspeicher bleiben frei. Beim Laufen durch den
Anfang des Levels zeigt es dort 20 bis 40 Bilder in der Sekunde, mit vielen Gegnern und Explosionen auf einmal auch weniger; das Original läuft mit 60. Bei wenigen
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
- **Stärke:** Gegner halten so viel aus wie im Original, und mit jeder Stufe treffen Sonic im Flug, Knuckles' dritter Schlag und sein Aufprall härter; der Aufprall reicht ab Stufe 2
  weiter, auf Stufe 3 bleiben Feuer zurück. Der Wirbel ist eine Säule, 20 breit und 120 hoch, und dreht Gegner um. Der Teamangriff trifft nach 470 Takten alle im Umkreis von 300.
- **Bonusringe:** Jede Figur kann einen der drei nehmen; wer alle drei hat, bekommt 10 Ringe.
- **Stimmen:** Sonic, Tails und Knuckles sprechen beim Angriff, beim Wechsel, auf Federn und Schienen und beim Sturz. Sprache mit `--language`; die Demo hat Englisch.
- **Titel, Levelname, Anzeige, Pause, Ergebnis** haben die Bilder und Bewegungen des Spiels.
- **Kamera:** Sie steht, wo die Kameradatei des Levels sie haben will: 316 Bereiche mit eigenem Ort, Ziel und Abstand, und wechselt so schnell, wie es dort steht.
- **Loopings:** 15 Wege führen das Team hindurch, in beide Richtungen.
- **Punkte, Leben, Kontrollpunkte:** Ringe, Gegner und Kisten zählen wie im Original, 100 Ringe geben ein Leben. Nach einem Sturz geht es am letzten Kontrollpunkt
  weiter, ohne Leben beginnt das Level neu.
- **Musik:** zweikanalig, mit der Schleife des Originals. Zurückgewandelt liegt der Fehler 24 bis 28 dB unter der Musik, auch nach jedem Rücksprung.
- **Töne** haben die Abtastrate und die Kanäle des Originals. Sprünge, Angriffe, Treffer, Ringe, Federn und anderes haben im Viewer den Ton, den
  das Programm dafür nennt.

Bewusst oder noch anders:

- Nach Augenmaß eingestellt, nicht gelesen: wo die Ziffern in Anzeige und Ergebnis stehen, der Zeitbonus und die Noten A bis E, Sonics Flug während des Teamangriffs, wie groß
  seine Explosion aussieht, wann genau wer spricht, das Funkeln beim Einsammeln und wie Käfige zerfallen.
- **Schienen** kommen in der Demo nicht vor. Sie sind nach dem Programm gebaut, aber nur mit einer erfundenen Schiene geprüft.
- **Bossgegner:** Die Demo enthält keinen einzigen, weder Modelle noch Bewegungen. Ohne Vorlage lassen sie sich nicht nachbauen.
- Auf dem Titelbild steht "Press Enter key", weil es ein Bild der PC-Version ist.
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
| `advertise/*`, `game_disp*.one`, `resulta_disp*.one`, `stgtitle/*`, `font/*` | Titel, Anzeige, Pause, Ergebnis, Levelname | was der Viewer zeigt |
| `sNN_db.bin`, `_pb`, `_p1` | was wo im Level steht | Platz und Werte ja; gezeigt werden die Arten aus `s01` |
| `sNN_cam.bin` | Bereiche der Kamera | ja, für das erste Team; neun Arten der Führung, die übrigen folgen dem Team |
| `se_*_tbl.bin` | welcher Ton wozu | die 39 Töne und 30 Stimmen, die der Viewer braucht |
| `*.exe` | Programm des Spiels | nur die vier Tabellen; wird nie gestartet |
| `sNN_light.bin` | Licht | ja |
| `textures/eff_shadow.txd` | Schatten | ja |
| `cmn_ptcl.bin`, `sNN_ptcl.bin`, `textures/cmn_effect.txd`, `textures/ef_uv00.txd` | Funken und Spritzer | die Arten in `s01` und alle für Treffer |

Die Demo wird in etwa 20 bis 30 Sekunden zu 22 MB.

**Die Vollversion ist nicht getestet**, weil hier keine vorliegt. Geprüft ist ihr Aufbau: Die Daten der Demo als Ordner `dvdroot` mit dem Programm daneben ergeben
Byte für Byte dasselbe wie die Demo selbst, und auch ohne lesbares Programm läuft die Umwandlung durch. Level, Figuren, Musik und Töne sollten
sich lesen lassen, da die Formate dieselben sind. Gegenstände, die es nur in anderen Leveln gibt, nennt der Konverter als unbekannt und zeigt sie nicht.

Die Formate der Ausgabe stehen oben in `bank.py` (Modelle, Bilder), `motion.py` (Bewegungen), `objects.py` (was wo steht), `play.py` (das Team und was es braucht), `ways.py` (Kamera, Loopings, Schienen), `screens.py` (Titel, Menüs, Anzeige), `sound.py` (Musik, Töne) und
`convert.py` (Rest), alle in `tools/shdata/`.
